#include "BackTapDetector.h"

#include <algorithm>
#include <cstdlib>

namespace {
constexpr int32_t ONE_G = 8192;
// In samples of 4 ms.
constexpr uint16_t STILL_BEFORE = 15;
constexpr uint16_t STILL_AFTER = 3;
constexpr uint16_t LONGEST_KNOCK = 35;
constexpr uint16_t SHORTEST_GAP = 18;  // anything sooner is the first knock still ringing
constexpr uint16_t SECOND_TAP_WITHIN = 110;
constexpr uint16_t SETTLING_TIME = 20;
constexpr uint16_t STILL_TO_RESTART = 40;
constexpr int32_t SAME_ANGLE = ONE_G * 8 / 100;  // about 5 degrees
}  // namespace

void BackTapDetector::setSensitivity(const uint8_t sensitivity) {
  const int32_t hundredthsOfG = sensitivity == GENTLE ? 12 : sensitivity == FIRM ? 35 : 20;
  knockLimit_ = ONE_G * hundredthsOfG / 100;
  stillLimit_ = std::max<int32_t>(ONE_G * 8 / 100, knockLimit_ / 3);
  reset();
}

void BackTapDetector::reset() {
  primed_ = false;
  still_ = 0;
  state_ = State::Idle;
}

bool BackTapDetector::feed(const int16_t x, const int16_t y, const int16_t z) {
  const int32_t sample[3] = {x, y, z};
  if (!primed_) {
    for (int axis = 0; axis < 3; ++axis) average_[axis] = sample[axis] * 16;
    primed_ = true;
  }
  int32_t before[3];
  std::copy(average_, average_ + 3, before);
  int32_t push[3];
  int32_t strongest = 0;
  for (int axis = 0; axis < 3; ++axis) {
    push[axis] = std::abs(sample[axis] - average_[axis] / 16);
    average_[axis] += sample[axis] - average_[axis] / 16;
    strongest = std::max(strongest, push[axis]);
  }
  const uint16_t stillBefore = still_;
  still_ = strongest < stillLimit_ ? static_cast<uint16_t>(std::min<int>(still_ + 1, UINT16_MAX)) : 0;
  if (sinceFirstTap_ < UINT16_MAX) ++sinceFirstTap_;

  const auto startKnock = [&](const bool second) {
    secondTap_ = second;
    if (!second) {
      sinceFirstTap_ = 0;
      std::copy(before, before + 3, angle_);
    }
    sinceKnock_ = 0;
    std::copy(push, push + 3, peak_);
    state_ = State::Knock;
  };

  switch (state_) {
    case State::Idle:
      if (strongest >= knockLimit_) {
        if (stillBefore >= STILL_BEFORE) {
          startKnock(false);
        } else {
          state_ = State::Busy;
        }
      }
      break;
    case State::Knock:
      for (int axis = 0; axis < 3; ++axis) peak_[axis] = std::max(peak_[axis], push[axis]);
      ++sinceKnock_;
      if (still_ < STILL_AFTER) {
        if (sinceKnock_ > LONGEST_KNOCK) state_ = State::Busy;
        break;
      }
      // Mostly through the case, not along it.
      if (peak_[2] * 3 < std::max(peak_[0], peak_[1]) * 2) {
        state_ = State::Busy;
      } else if (secondTap_) {
        sinceKnock_ = 0;
        state_ = State::Settling;
      } else {
        state_ = State::Waiting;
      }
      break;
    case State::Waiting:
      if (strongest >= knockLimit_) {
        if (sinceFirstTap_ < SHORTEST_GAP) {
          state_ = State::Knock;
        } else {
          startKnock(true);
        }
      } else if (sinceFirstTap_ > SECOND_TAP_WITHIN) {
        state_ = State::Idle;
      }
      break;
    case State::Settling: {
      if (strongest >= knockLimit_ && sinceKnock_ >= SHORTEST_GAP) {
        state_ = State::Busy;
        break;
      }
      if (++sinceKnock_ < SETTLING_TIME) break;
      state_ = State::Busy;
      for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(average_[axis] - angle_[axis]) / 16 > SAME_ANGLE) return false;
      }
      return true;
    }
    case State::Busy:
      if (still_ >= STILL_TO_RESTART) state_ = State::Idle;
      break;
  }
  return false;
}
