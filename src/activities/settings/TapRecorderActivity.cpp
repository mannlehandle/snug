#include <HalTiltSensor.h>

#if HAL_TAP_RECORDER

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <cstdio>

#include "MappedInputManager.h"
#include "TapRecorderActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr unsigned long RECORDING_MS = 20000;
constexpr size_t MAX_SAMPLES = 22000;  // 20 seconds at 1000 Hz, and some to spare
constexpr int MAX_FILES = 99;
constexpr int TEXT_MARGIN = 40;
constexpr int MAX_LINES = 8;
}  // namespace

void TapRecorderActivity::onExit() {
  halTiltSensor.recordTaps(nullptr, 0);
  Activity::onExit();
}

void TapRecorderActivity::show(const State next) {
  {
    RenderLock lock(*this);
    state = next;
  }
  requestUpdateAndWait();
}

void TapRecorderActivity::start() {
  if (!samples) samples = HalMemory::allocatePsram(MAX_SAMPLES * 3 * sizeof(int16_t));
  if (!samples) {
    LOG_ERR("TAP", "OOM: recording");
    show(State::Failed);
    return;
  }
  show(State::Recording);
  halTiltSensor.recordTaps(reinterpret_cast<int16_t*>(samples.get()), MAX_SAMPLES);
  startedMs = millis();
}

void TapRecorderActivity::save() {
  const size_t count = halTiltSensor.recordedTapSamples();
  const unsigned long elapsed = millis() - startedMs;
  halTiltSensor.recordTaps(nullptr, 0);
  char name[24];
  int number = 1;
  do {
    snprintf(name, sizeof(name), "/snug-taps-%d.bin", number);
  } while (Storage.exists(name) && ++number <= MAX_FILES);
  path = name;
  // "TAP1", how many samples, how many milliseconds, then x, y, and z of each, 8192 to 1 g.
  const uint32_t header[] = {0x31504154, static_cast<uint32_t>(count), static_cast<uint32_t>(elapsed)};
  const size_t bytes = count * 3 * sizeof(int16_t);
  HalFile file;
  const bool saved = count > 0 && number <= MAX_FILES && Storage.openFileForWrite("TAP", path, file) &&
                     file.write(header, sizeof(header)) == sizeof(header) && file.write(samples.get(), bytes) == bytes;
  const bool started = static_cast<bool>(file);
  if (started) file.close();
  if (started && !saved) Storage.remove(path.c_str());
  LOG_INF("TAP", "Recorded %u samples in %lu ms", static_cast<unsigned>(count), elapsed);
  show(saved ? State::Saved : State::Failed);
}

void TapRecorderActivity::loop() {
  if (state == State::Recording) {
    if (millis() - startedMs >= RECORDING_MS) save();
    return;
  }
  int x = 0;
  int y = 0;
  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
  } else if (mappedInput.wasPressed(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
    start();
  }
}

void TapRecorderActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_TAP_RECORDER));
  std::string text;
  switch (state) {
    case State::Ready:
      text = tr(STR_TAP_RECORDER_READY);
      break;
    case State::Recording:
      text = tr(STR_TAP_RECORDER_RUNNING);
      break;
    case State::Saved:
      text = std::string(tr(STR_TAP_RECORDER_SAVED)) + " " + path.substr(1);
      break;
    case State::Failed:
      text = tr(STR_TAP_RECORDER_FAILED);
      break;
  }
  const auto lines = renderer.wrappedText(UI_12_FONT_ID, text.c_str(), width - 2 * TEXT_MARGIN, MAX_LINES);
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID) * 5 / 4;
  int y = (renderer.getScreenHeight() - lineHeight * static_cast<int>(lines.size())) / 2;
  for (const auto& line : lines) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, line.c_str());
    y += lineHeight;
  }
  if (state != State::Recording) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_TAP_RECORDER_START), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}

#endif
