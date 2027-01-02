#include "BackTapDetector.h"

#include <algorithm>
#include <cstdlib>

namespace {
constexpr int32_t ONE_G = 8192;
constexpr int32_t KNOCK_LIMIT = ONE_G * 12 / 100;  // the lightest tap that counts
constexpr int32_t STILL_LIMIT = ONE_G * 8 / 100;
// In samples of 4 ms.
constexpr uint16_t STILL_BEFORE = 15;
constexpr uint16_t LONGEST_NUDGE = 8;  // a hand can move the device a little just before it taps
constexpr int32_t NUDGE_TO_KNOCK = 4;  // the tap is at least this much stronger
constexpr uint16_t STILL_AFTER = 3;
constexpr uint16_t LONGEST_KNOCK = 35;
constexpr uint16_t SHORTEST_GAP = 18;  // anything sooner is the first knock still ringing
constexpr uint16_t SECOND_TAP_WITHIN = 110;
constexpr uint16_t SETTLING_TIME = 20;
constexpr uint16_t ANGLE_BACK_WITHIN = 75;  // a hard tap tips the device for a moment
constexpr uint16_t STILL_TO_RESTART = 40;
constexpr int32_t SAME_ANGLE = ONE_G * 10 / 100;  // about 6 degrees
}  // namespace

void BackTapDetector::reset() {
  primed_ = false;
  gathered_ = 0;
  still_ = 0;
  stillBeforeMove_ = 0;
  moving_ = 0;
  nudge_ = 0;
  state_ = State::Idle;
}

bool BackTapDetector::feedFast(const int16_t x, const int16_t y, const int16_t z) {
  constexpr uint8_t PER_SAMPLE = 4;
  const int16_t sample[3] = {x, y, z};
  for (int axis = 0; axis < 3; ++axis) {
    const int32_t average = primed_ ? average_[axis] / 16 : strongest_[axis];
    if (gathered_ == 0 || std::abs(sample[axis] - average) > std::abs(strongest_[axis] - average)) {
      strongest_[axis] = sample[axis];
    }
  }
  if (++gathered_ < PER_SAMPLE) return false;
  gathered_ = 0;
  return feed(strongest_[0], strongest_[1], strongest_[2]);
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
  if (strongest < STILL_LIMIT) {
    still_ = static_cast<uint16_t>(std::min<int>(still_ + 1, UINT16_MAX));
  } else {
    if (still_ > 0) {
      stillBeforeMove_ = still_;
      moving_ = 0;
      nudge_ = 0;
    }
    still_ = 0;
    moving_ = static_cast<uint16_t>(std::min<int>(moving_ + 1, UINT16_MAX));
  }
  if (sinceFirstTap_ < UINT16_MAX) ++sinceFirstTap_;
  const int32_t knockPeak = std::max({peak_[0], peak_[1], peak_[2]});
  quiet_ = strongest < std::max(STILL_LIMIT, knockPeak / 4)
               ? static_cast<uint16_t>(std::min<int>(quiet_ + 1, UINT16_MAX))
               : 0;
  const bool knocked = strongest >= std::max(KNOCK_LIMIT, knockPeak * 3 / 10);

  const auto startKnock = [&](const bool second) {
    secondTap_ = second;
    if (!second) {
      sinceFirstTap_ = 0;
      std::copy(before, before + 3, angle_);
    }
    sinceKnock_ = 0;
    quiet_ = 0;
    std::copy(push, push + 3, peak_);
    state_ = State::Knock;
  };

  switch (state_) {
    case State::Idle:
      if (strongest >= KNOCK_LIMIT) {
        if (stillBeforeMove_ >= STILL_BEFORE && moving_ <= LONGEST_NUDGE && strongest >= nudge_ * NUDGE_TO_KNOCK) {
          startKnock(false);
        } else {
          state_ = State::Busy;
        }
      } else if (still_ == 0) {
        nudge_ = std::max(nudge_, strongest);
      }
      break;
    case State::Knock:
      for (int axis = 0; axis < 3; ++axis) peak_[axis] = std::max(peak_[axis], push[axis]);
      ++sinceKnock_;
      if (quiet_ < STILL_AFTER) {
        if (sinceKnock_ > LONGEST_KNOCK) state_ = State::Busy;
        break;
      }
      // Mostly through the case, not along it.
      if (peak_[2] * 2 < std::max(peak_[0], peak_[1])) {
        state_ = State::Busy;
      } else if (secondTap_) {
        sinceKnock_ = 0;
        state_ = State::Settling;
      } else {
        state_ = State::Waiting;
      }
      break;
    case State::Waiting:
      if (knocked) {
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
      if (++sinceKnock_ < SETTLING_TIME) break;
      bool sameAngle = true;
      for (int axis = 0; axis < 3; ++axis) {
        sameAngle = sameAngle && std::abs(average_[axis] - angle_[axis]) / 16 <= SAME_ANGLE;
      }
      if (sameAngle || sinceKnock_ >= ANGLE_BACK_WITHIN || knocked) state_ = State::Busy;
      return sameAngle;
    }
    case State::Busy:
      if (still_ >= STILL_TO_RESTART) state_ = State::Idle;
      break;
  }
  return false;
}
