#pragma once

#include <cstdint>

// Finds a double tap on the back of the device in a stream of accelerometer
// samples (250 Hz, 8192 per g). A tap is a short knock straight through the
// case, with stillness before and after it, and it leaves the device at the same
// angle; walking isn't still, and putting the device down changes its angle.
class BackTapDetector {
 public:
  enum Sensitivity : uint8_t { OFF = 0, GENTLE = 1, NORMAL = 2, FIRM = 3 };

  void setSensitivity(uint8_t sensitivity);
  void reset();
  // True on the sample that completes a double tap.
  bool feed(int16_t x, int16_t y, int16_t z);

 private:
  enum class State : uint8_t { Idle, Knock, Waiting, Settling, Busy };

  int32_t average_[3] = {};  // gravity and slow movement, in 1/16 of a sample unit
  int32_t peak_[3] = {};     // strongest push of the current knock, per axis
  int32_t angle_[3] = {};    // gravity before the first tap
  int32_t knockLimit_ = 0;
  int32_t stillLimit_ = 0;
  uint16_t still_ = 0;       // samples since the last movement
  uint16_t sinceKnock_ = 0;  // samples since the current knock began
  uint16_t sinceFirstTap_ = 0;
  bool secondTap_ = false;
  bool primed_ = false;
  State state_ = State::Idle;
};
