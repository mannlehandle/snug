#pragma once

#include <cstdint>

// Finds a double tap on the back of the device in a stream of accelerometer
// samples (250 Hz, 8192 per g). A tap is a short knock straight through the
// case, with stillness before and after it, and it leaves the device at the same
// angle; walking isn't still, and putting the device down changes its angle.
// Everything after a knock is measured against its strength, so a hard tap may
// ring and push the device about for longer than a light one.
class BackTapDetector {
 public:
  void reset();
  // True on the sample that completes a double tap.
  bool feed(int16_t x, int16_t y, int16_t z);
  // The same at 1000 Hz. A knock on a stiff case can come and go between two slower samples.
  bool feedFast(int16_t x, int16_t y, int16_t z);

 private:
  enum class State : uint8_t { Idle, Knock, Waiting, Settling, Busy };

  int32_t average_[3] = {};       // gravity and slow movement, in 1/16 of a sample unit
  int32_t peak_[3] = {};          // strongest push of the current knock, per axis
  int32_t angle_[3] = {};         // gravity before the first tap
  uint16_t still_ = 0;            // samples since the last movement
  uint16_t stillBeforeMove_ = 0;  // how long it was still before the current movement
  uint16_t moving_ = 0;           // samples since that movement began
  int32_t nudge_ = 0;             // its strongest push so far
  uint16_t quiet_ = 0;            // samples since the current knock last rang
  uint16_t sinceKnock_ = 0;       // samples since the current knock began
  uint16_t sinceFirstTap_ = 0;
  uint8_t gathered_ = 0;       // fast samples in strongest_
  int16_t strongest_[3] = {};  // per axis, the one furthest from the average
  bool secondTap_ = false;
  bool primed_ = false;
  State state_ = State::Idle;
};
