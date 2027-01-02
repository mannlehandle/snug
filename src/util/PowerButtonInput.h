#pragma once

#include <cstdint>

class PowerButtonInput {
 public:
  static constexpr uint16_t LONG_PRESS_MS = 400;

  void begin(bool suppressHold, bool held) {
    state = !held ? State::Normal : suppressHold ? State::Suppressed : State::LongOnly;
    shortRelease = sleepRequested = consumedRelease = longPress = false;
    longPressDone = held;  // A hold that began before now cannot run the long-press action.
  }

  // longPressMs is when a hold runs its own action, once; 0 = holding only sleeps.
  void update(bool held, bool released, uint32_t heldMs, uint16_t sleepThresholdMs, uint16_t longPressMs = 0) {
    shortRelease = sleepRequested = consumedRelease = longPress = false;
    if (state == State::Normal && (held || released) && heldMs > LONG_PRESS_MS) state = State::LongOnly;
    sleepRequested = (held || released) && state != State::Suppressed && heldMs > sleepThresholdMs;
    if (longPressMs > 0 && (held || released) && !longPressDone && !sleepRequested && heldMs > longPressMs) {
      longPress = longPressDone = true;
    }
    if (released || !held) {
      shortRelease = released && state == State::Normal;
      // A late poll can see the whole hold at its release: that frame still carries the action.
      consumedRelease = released && !shortRelease && !longPress;
      longPressDone = false;
      state = State::Normal;
      return;
    }
  }

  void consume() {
    state = State::Suppressed;
    shortRelease = sleepRequested = longPress = false;
    longPressDone = true;
  }

  bool wasShortReleased() const { return shortRelease; }
  bool wasLongPressed() const { return longPress; }
  bool shouldSleep() const { return sleepRequested; }
  bool wasReleaseConsumed() const { return consumedRelease; }
  bool suppressesHold() const { return state == State::Suppressed; }

 private:
  enum class State : uint8_t { Suppressed, LongOnly, Normal };
  State state = State::Suppressed;
  bool shortRelease = false;
  bool sleepRequested = false;
  bool consumedRelease = false;
  bool longPress = false;
  bool longPressDone = true;
};
