#include "HalTiltSensor.h"

#include <BoardConfig.h>
#include <I2cBusLock.h>
#include <Logging.h>
#include <Wire.h>

#include <algorithm>
#include <cstring>

HalTiltSensor halTiltSensor;  // Singleton instance

// Boards with a QMI8658; the rest leave the tap code out.
#define HAL_BACK_TAP (FREEINK_DEVICE_X3 || FREEINK_DEVICE_X4CLASSIC || FREEINK_DEVICE_PICCO || FREEINK_DEVICE_WS397)

#if HAL_BACK_TAP
namespace {
// QMI8658 registers (datasheet sections 5 and 8). Imu covers the rest of the chip.
constexpr uint8_t REG_WHO_AM_I = 0x00;
constexpr uint8_t WHO_AM_I_QMI8658 = 0x05;
constexpr uint8_t REG_CTRL2 = 0x03;
constexpr uint8_t CTRL2_4G = 0x10;
constexpr uint8_t REG_CTRL3 = 0x04;
constexpr uint8_t CTRL3_512DPS = 0x50;
// The low bits of both. With both sensors on, the queue needs one shared rate.
#if BOARD_HAS_PSRAM
constexpr bool FAST_TAPS = true;
constexpr uint8_t TAP_RATE = 0x03;  // 1000 Hz
#else
constexpr bool FAST_TAPS = false;   // these readers idle at 10 MHz, too slow to keep up
constexpr uint8_t TAP_RATE = 0x05;  // 250 Hz
#endif
constexpr uint8_t REG_CTRL7 = 0x08;
constexpr uint8_t CTRL7_ACCELEROMETER = 0x01;
constexpr uint8_t CTRL7_BOTH = 0x03;
constexpr uint8_t REG_CTRL8 = 0x09;
constexpr uint8_t CTRL8_POLL_COMMANDS = 0x80;
constexpr uint8_t REG_CTRL9 = 0x0A;
constexpr uint8_t COMMAND_ACK = 0x00;
constexpr uint8_t COMMAND_RESET_FIFO = 0x04;
constexpr uint8_t COMMAND_READ_FIFO = 0x05;
constexpr uint8_t REG_FIFO_CTRL = 0x14;
constexpr uint8_t FIFO_OFF = 0x00;
constexpr uint8_t FIFO_STREAM_128 = 0x0E;  // keeps the newest 128 samples
constexpr uint8_t REG_FIFO_COUNT = 0x15;
constexpr uint8_t REG_FIFO_DATA = 0x17;
constexpr uint8_t REG_STATUS_INT = 0x2D;
constexpr uint8_t STATUS_COMMAND_DONE = 0x80;
constexpr unsigned long COMMAND_TIMEOUT_MS = 20;
constexpr size_t FIFO_CHUNK = 120;  // whole samples, within Wire's 128-byte buffer

TwoWire& sensorWire() {
#if SOC_I2C_NUM > 1
  return BoardConfig::ACTIVE.sensors.i2cBus == 1 ? Wire1 : Wire;
#else
  return Wire;
#endif
}

bool writeRegister(const uint8_t address, const uint8_t reg, const uint8_t value) {
  const freeink::I2cBusLock lock;
  auto& wire = sensorWire();
  wire.beginTransmission(address);
  wire.write(reg);
  wire.write(value);
  return wire.endTransmission() == 0;
}

bool readRegisters(const uint8_t address, const uint8_t reg, uint8_t* out, const size_t length) {
  const freeink::I2cBusLock lock;
  auto& wire = sensorWire();
  wire.beginTransmission(address);
  wire.write(reg);
  if (wire.endTransmission(false) != 0) return false;
  if (wire.requestFrom(address, length, true) < length) return false;
  for (size_t i = 0; i < length; ++i) out[i] = static_cast<uint8_t>(wire.read());
  return true;
}

bool waitForCommand(const uint8_t address, const bool done) {
  const unsigned long start = millis();
  do {
    uint8_t status = 0;
    if (!readRegisters(address, REG_STATUS_INT, &status, 1)) return false;
    if (((status & STATUS_COMMAND_DONE) != 0) == done) return true;
    delay(1);
  } while (millis() - start < COMMAND_TIMEOUT_MS);
  return false;
}

bool runCommand(const uint8_t address, const uint8_t command) {
  if (!writeRegister(address, REG_CTRL9, command)) return false;
  const bool done = waitForCommand(address, true);
  if (!writeRegister(address, REG_CTRL9, COMMAND_ACK)) return false;
  return waitForCommand(address, false) && done;
}
}  // namespace
#endif

bool HalTiltSensor::readGyro(float& gx, float& gy, float& gz) const {
  Imu::Sample sample;
  if (!_sdkImu.read(sample)) return false;
  gx = sample.gx;
  gy = sample.gy;
  gz = sample.gz;
  return true;
}

void HalTiltSensor::begin() {
  if (!_sdkImu.begin()) {
    LOG_ERR("GYR", "SDK IMU not found");
    return;
  }
  // begin() leaves the sensors sampling; stand them by until tilt page turn
  // actually wakes them, so a disabled IMU doesn't drain the battery.
  if (!_sdkImu.sleep()) {
    LOG_ERR("GYR", "IMU standby failed");
  }
  // Tilt detection reads the gyro; accelerometer-only parts (SC7A20H) can't drive it.
  _available = _sdkImu.hasGyroscope();
  if (!_available) {
    LOG_INF("GYR", "IMU has no gyroscope");
    return;
  }
  _initMs = millis();
  _lastPollMs = millis();
#if HAL_BACK_TAP
  findTapSensor();
#endif
  LOG_INF("GYR", "SDK IMU initialized");
}

bool HalTiltSensor::wake() {
  if (!_available) {
    return false;
  }

  if (!_sdkImu.wake()) {
    LOG_ERR("GYR", "IMU wake failed");
    return false;
  }

  _lastPollMs = millis();
  _lastTiltMs = millis();
  _wakeMs = millis();
  _isAwake = true;
  return true;
}

bool HalTiltSensor::deepSleep() {
  if (!_available) {
    return false;
  }

  if (!_sdkImu.sleep()) {
    LOG_ERR("GYR", "IMU sleep failed");
    return false;
  }

  clearPendingEvents();
  _inTilt = false;
  _isAwake = false;
  _tapSampling = false;
  return true;
}

#if HAL_BACK_TAP
void HalTiltSensor::findTapSensor() {
  const auto& sensors = BoardConfig::ACTIVE.sensors;
  if (sensors.imuType != BoardConfig::ImuType::Qmi8658) return;
  const uint8_t other = sensors.imuAddr == 0x6A ? 0x6B : 0x6A;
  for (const uint8_t address : {sensors.imuAddr, other}) {
    uint8_t id = 0;
    if (readRegisters(address, REG_WHO_AM_I, &id, 1) && id == WHO_AM_I_QMI8658) {
      _tapAddr = address;
      return;
    }
  }
}

// The chip only takes these settings while it isn't measuring.
bool HalTiltSensor::startTapSampling(const bool withTilt) {
  const bool ok = writeRegister(_tapAddr, REG_CTRL7, 0) && writeRegister(_tapAddr, REG_CTRL2, CTRL2_4G | TAP_RATE) &&
                  writeRegister(_tapAddr, REG_CTRL3, CTRL3_512DPS | TAP_RATE) &&
                  writeRegister(_tapAddr, REG_CTRL8, CTRL8_POLL_COMMANDS) && runCommand(_tapAddr, COMMAND_RESET_FIFO) &&
                  writeRegister(_tapAddr, REG_FIFO_CTRL, FIFO_STREAM_128) &&
                  writeRegister(_tapAddr, REG_CTRL7, withTilt ? CTRL7_BOTH : CTRL7_ACCELEROMETER);
  if (!ok) {
    LOG_ERR("TAP", "Back tap setup failed");
    stopTapSampling(withTilt);
  }
  _wakeMs = millis();  // the gyroscope settles again
  _tapWithTilt = withTilt;
  _tapDataMs = millis();
  _tapDetector.reset();
  return ok;
}

// Leaves the chip as Imu set it up, apart from the accelerometer's range, which tilt doesn't use.
void HalTiltSensor::stopTapSampling(const bool withTilt) {
  writeRegister(_tapAddr, REG_FIFO_CTRL, FIFO_OFF);
  writeRegister(_tapAddr, REG_CTRL7, withTilt ? CTRL7_BOTH : 0);
  _wakeMs = millis();
  _tapSampling = false;
}

void HalTiltSensor::pollTaps(const bool listening, const bool inputActive) {
  const unsigned long now = millis();
  if (!listening || inputActive) {
    _tapEvent = false;
    _tapIgnoreUntilMs = now + TAP_IGNORE_AFTER_INPUT_MS;
  }
  if (!listening || now - _tapPollMs < TAP_POLL_INTERVAL_MS) return;
  _tapPollMs = now;
  uint8_t count[2];
  const bool counted = readRegisters(_tapAddr, REG_FIFO_COUNT, count, sizeof(count));
  const size_t sampleSize = _tapWithTilt ? 12 : 6;  // acceleration, then rotation when tilt is on
  size_t remaining = counted ? 2 * (((count[1] & 0x03) << 8) | count[0]) : 0;
  remaining -= remaining % sampleSize;
  if (remaining == 0) {
    // A running chip has new samples by now.
    if (now - _tapDataMs > TAP_SILENCE_MS) {
      LOG_ERR("TAP", "No samples, restarting");
      _tapSampling = false;
    }
    return;
  }
  // Without the command the data registers read as zeros, so start over.
  if (!runCommand(_tapAddr, COMMAND_READ_FIFO)) {
    _tapSampling = false;
    return;
  }
  _tapDataMs = now;
  const bool ignore = static_cast<long>(_tapIgnoreUntilMs - now) > 0;
  if (ignore) _tapDetector.reset();
  uint8_t data[FIFO_CHUNK];
  while (remaining > 0) {
    const size_t length = std::min(remaining, sizeof(data));
    if (!readRegisters(_tapAddr, REG_FIFO_DATA, data, length)) {
      _tapSampling = false;  // the queue may be out of step
      return;
    }
    remaining -= length;
    if (_recording) {
      for (size_t i = 0; i + 6 <= length && _recorded < _recordingCapacity; i += sampleSize) {
        std::memcpy(_recording + 3 * _recorded++, data + i, 6);
      }
    }
    if (ignore) continue;
    for (size_t i = 0; i + 6 <= length; i += sampleSize) {
      const auto value = [&](const size_t at) { return static_cast<int16_t>(data[i + at] | data[i + at + 1] << 8); };
      const bool tapped = FAST_TAPS ? _tapDetector.feedFast(value(0), value(2), value(4))
                                    : _tapDetector.feed(value(0), value(2), value(4));
      if (!tapped) continue;
      _tapEvent = true;
      _tapEventMs = now;
      _hadActivity = true;
      LOG_INF("TAP", "Back tapped twice");
    }
  }
  // Ends the read and resumes the queue.
  if (!writeRegister(_tapAddr, REG_FIFO_CTRL, FIFO_STREAM_128)) _tapSampling = false;
}
#endif

void HalTiltSensor::update(const uint8_t mode, const uint8_t orientation, const bool inReader, const bool backTap,
                           const bool inputActive) {
  if (!_available) {
    return;
  }

  const bool tilt = mode != CrossPointTiltPageTurn::TILT_OFF;
  const bool taps = (backTap || _recording) && _tapAddr != 0;
  const bool listening = inReader || _recording;
  // State machine: wake up or sleep based on the enabled flags
  if ((tilt || taps) && !_isAwake) {
    _isAwake = wake();
    return;
  } else if (!tilt && !taps && _isAwake) {
    _isAwake = !deepSleep();
    return;
  }
  if (!_isAwake) return;

#if HAL_BACK_TAP
  if (taps) {
    // Start afresh with each book: the queue has overflowed since the last one.
    if (listening && !_tapListening) _tapSampling = false;
    _tapListening = listening;
    if (_tapSampling && _tapWithTilt == tilt) {
      pollTaps(listening, inputActive);
    } else if (_tapSampling || millis() - _tapPollMs >= TAP_RETRY_MS) {
      _tapSampling = startTapSampling(tilt);
      _tapPollMs = millis();
    }
  } else if (_tapSampling) {
    stopTapSampling(tilt);
  }
#endif

  // Skip the gyroscope, and its I2C traffic, outside the reader
  if (tilt && inReader) updateTilt(mode, orientation);
}

void HalTiltSensor::updateTilt(const uint8_t mode, const uint8_t orientation) {
  const unsigned long now = millis();
  // Stabilization: discard readings during gyro startup transient
  if ((now - _wakeMs) < WAKE_STABILIZE_MS) {
    return;
  }

  if ((now - _lastPollMs) < POLL_INTERVAL_MS) {
    return;
  }
  _lastPollMs = now;

  float gx, gy, gz;
  if (!readGyro(gx, gy, gz)) {
    return;
  }

  // Map the gyro axis to left/right tilt based on reader orientation.
  // On the X3 PCB: X axis = left/right in portrait, Y axis = left/right in landscape.
  float tiltAxis;
  switch (orientation) {
    case CrossPointOrientation::PORTRAIT:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? -gx : gx;
      break;
    case CrossPointOrientation::INVERTED:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? gx : -gx;
      break;
    case CrossPointOrientation::LANDSCAPE_CW:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? gy : -gy;
      break;
    case CrossPointOrientation::LANDSCAPE_CCW:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? -gy : gy;
      break;
    default:
      tiltAxis = gx;
      break;
  }

  if (_inTilt) {
    // Wait for device to return to neutral before allowing next trigger
    if (fabsf(tiltAxis) < NEUTRAL_RATE_DPS) {
      _inTilt = false;
    }
  } else {
    // Check for new tilt gesture (with cooldown)
    if ((now - _lastTiltMs) >= COOLDOWN_MS) {
      if (tiltAxis > RATE_THRESHOLD_DPS) {
        _tiltForwardEvent = true;
        _hadActivity = true;
        _inTilt = true;
        _lastTiltMs = now;
        LOG_INF("GYR", "Forward Trigger=(%.1f) dps", tiltAxis);
      } else if (tiltAxis < -RATE_THRESHOLD_DPS) {
        _tiltBackEvent = true;
        _hadActivity = true;
        _inTilt = true;
        _lastTiltMs = now;
        LOG_INF("GYR", "Backward Trigger=(%.1f) dps", tiltAxis);
      }
    }
  }
}

bool HalTiltSensor::wasTiltedForward() {
  const bool val = _tiltForwardEvent;
  _tiltForwardEvent = false;
  return val;
}

bool HalTiltSensor::wasTiltedBack() {
  const bool val = _tiltBackEvent;
  _tiltBackEvent = false;
  return val;
}

void HalTiltSensor::recordTaps(int16_t* samples, const size_t capacity) {
  _recording = samples;
  _recordingCapacity = capacity;
  if (samples) _recorded = 0;
  _tapEvent = false;
}

bool HalTiltSensor::wasBackTapped() {
  const bool tapped = _tapEvent && millis() - _tapEventMs < TAP_EVENT_LIFETIME_MS;
  _tapEvent = false;
  return tapped;
}

bool HalTiltSensor::hadActivity() {
  const bool val = _hadActivity;
  _hadActivity = false;
  return val;
}

void HalTiltSensor::clearPendingEvents() {
  _tiltForwardEvent = false;
  _tiltBackEvent = false;
  _tapEvent = false;
  _hadActivity = false;
  // Intentionally preserve _inTilt so a held tilt doesn't retrigger on next poll
}
