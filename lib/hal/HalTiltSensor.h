#pragma once

#include <Arduino.h>
#include <Imu.h>

#include "BackTapDetector.h"

// TODO: Move enums into new header and share with CrossPointSettings.h
namespace CrossPointOrientation {
enum Value : uint8_t { PORTRAIT = 0, LANDSCAPE_CW = 1, INVERTED = 2, LANDSCAPE_CCW = 3 };
}

namespace CrossPointTiltPageTurn {
enum Value : uint8_t { TILT_OFF = 0, TILT_NORMAL = 1, TILT_INVERTED = 2 };
}

class HalTiltSensor;
extern HalTiltSensor halTiltSensor;  // Singleton

class HalTiltSensor {
  bool _available = false;
  mutable Imu _sdkImu;

  // Tilt gesture state machine
  bool _tiltForwardEvent = false;  // Consumed by wasTiltedForward()
  bool _tiltBackEvent = false;     // Consumed by wasTiltedBack()
  bool _hadActivity = false;       // Non-consuming flag for sleep timer
  bool _inTilt = false;            // Currently tilted past threshold
  bool _isAwake = false;           // Tracks power state
  unsigned long _initMs = 0;       // Timestamp of sensor init
  unsigned long _lastTiltMs = 0;   // Debounce / cooldown
  unsigned long _wakeMs = 0;       // Timestamp of last wake() for stabilization

  // Tuning constants
  static constexpr float RATE_THRESHOLD_DPS = 270.0f;      // Deg/sec speed to trigger flick
  static constexpr float NEUTRAL_RATE_DPS = 50.0f;         // Must stop moving below this rate before next trigger
  static constexpr unsigned long COOLDOWN_MS = 600;        // Minimum ms between triggers
  static constexpr unsigned long POLL_INTERVAL_MS = 50;    // 20 Hz polling
  static constexpr unsigned long WAKE_STABILIZE_MS = 300;  // Ignore readings after wake

  mutable unsigned long _lastPollMs = 0;

  bool readGyro(float& gx, float& gy, float& gz) const;

  // Double tap on the back (QMI8658 only). The chip queues half a second of
  // samples, so a busy main loop doesn't miss a knock.
  static constexpr unsigned long TAP_POLL_INTERVAL_MS = 30;
  static constexpr unsigned long TAP_RETRY_MS = 100;
  static constexpr unsigned long TAP_SILENCE_MS = 300;
  static constexpr unsigned long TAP_IGNORE_AFTER_INPUT_MS = 300;  // a button press knocks the case too
  static constexpr unsigned long TAP_EVENT_LIFETIME_MS = 500;      // a tap nobody asked about is dropped
  BackTapDetector _tapDetector;
  uint8_t _tapAddr = 0;  // the chip's I2C address; 0 when it can't sense taps
  bool _tapSampling = false;
  bool _tapWithTilt = false;
  bool _tapListening = false;
  bool _tapEvent = false;
  unsigned long _tapEventMs = 0;
  unsigned long _tapPollMs = 0;
  unsigned long _tapDataMs = 0;  // when samples last arrived
  unsigned long _tapIgnoreUntilMs = 0;
  int16_t* _recording = nullptr;  // x, y, and z of each sample
  size_t _recordingCapacity = 0;
  size_t _recorded = 0;

  void findTapSensor();
  bool startTapSampling(bool withTilt);
  void stopTapSampling(bool withTilt);
  void pollTaps(bool listening, bool inputActive);
  void updateTilt(uint8_t mode, uint8_t orientation);

 public:
  // Call after BoardConfig has selected the active device.
  void begin();

  // Enables tilt polling state
  bool wake();

  // Puts tilt polling state to sleep
  bool deepSleep();

  // True if an IMU is present on this device
  bool isAvailable() const { return _available; }

  // Poll the sensor and update the tilt and back tap gestures.
  // inputActive is true while a button or the screen is in use.
  void update(uint8_t mode, uint8_t orientation, bool inReader, bool backTap, bool inputActive);

  bool canSenseBackTaps() const { return _available && _tapAddr != 0; }

  // Keeps every sample in `samples`, three values each, until called with null.
  void recordTaps(int16_t* samples, size_t capacity);
  size_t recordedTapSamples() const { return _recorded; }

  // Returns true once per double tap on the back. Consumed on read.
  bool wasBackTapped();

  // Returns true once per tilt-forward gesture (next page direction).
  // Consumed on read — subsequent calls return false until next gesture.
  bool wasTiltedForward();

  // Returns true once per tilt-back gesture (previous page direction).
  // Consumed on read.
  bool wasTiltedBack();

  // Non-consuming: true if any tilt activity occurred since last call.
  // Used to reset the auto-sleep inactivity timer.
  bool hadActivity();

  // Discard any pending tilt events (call when leaving reader or disabling tilt).
  void clearPendingEvents();
};
