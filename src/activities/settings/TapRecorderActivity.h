#pragma once

#include <HalMemory.h>

#include <cstdint>
#include <string>

#include "activities/Activity.h"

// Saves what the motion sensor feels while the reader is tapped, so back taps
// can be tuned to a real device. Needs PSRAM for the recording.
class TapRecorderActivity final : public Activity {
 public:
  TapRecorderActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TapRecorder", renderer, mappedInput) {}

  void onExit() override;
  void loop() override;
  // The sensor's queue holds only an eighth of a second.
  bool skipLoopDelay() override { return state == State::Recording; }
  bool preventAutoSleep() override { return state == State::Recording; }
  void render(RenderLock&&) override;

 private:
  enum class State : uint8_t { Ready, Recording, Saved, Failed };

  void start();
  void save();
  void show(State next);

  State state = State::Ready;
  HalMemory::PsramBuffer samples;  // x, y, and z of each, as int16_t
  unsigned long startedMs = 0;
  std::string path;
};
