#include "EndOfBookOptions.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "ReaderUtils.h"
// ReaderUtils.h pulls in ActivityManager.h, which only forward-declares Activity while holding
// std::unique_ptr<Activity> members. Destroying that unique_ptr needs the complete type, so the
// definition must be visible here.
#include "activities/Activity.h"
#include "components/TitleFont.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"
#include "util/NextBookFinder.h"
#include "util/NextReads.h"
#include "util/ReadingTime.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_ROW = 1;
constexpr int TITLE_MARGIN = 32;
constexpr int TITLE_LINES = 3;

// Display name without the file extension, mirroring the file browser rows
std::string displayName(const std::string& filename) {
  const auto pos = filename.rfind('.');
  return filename.substr(0, pos);
}
}  // namespace

EndOfBookOptions::EndOfBookOptions(GfxRenderer& renderer) : UiAppHost(renderer), renderer(renderer) {}

void EndOfBookOptions::loadOnce(const std::string& currentBookPath, const std::string& title,
                                const BookHistory& history) {
  if (loaded()) return;
  bookTitle = titleFont::shortTitle(title);
  if (!history.empty()) startedText = startedOn(history.started);
  if (history.seconds >= 60) durationText = readingDuration(history.seconds / 60);

  size_t upNextCount = 0;
  const auto books = booksToReadAfter(currentBookPath, MAX_SUGGESTIONS, upNextCount);
  for (size_t i = 0; i < books.size(); ++i) {
    paths.push_back(books[i].path);
    addRow(titleFont::shortTitle(books[i].title), i == 0 && upNextCount > 0 ? tr(STR_UP_NEXT)
                                                  : i == upNextCount        ? tr(STR_SUGGESTED)
                                                                            : nullptr);
  }
  if (paths.empty()) {
    const std::string folder = FsHelpers::extractFolderPath(currentBookPath);
    for (const auto& name : NextBookFinder::findNextBooks(currentBookPath, MAX_SUGGESTIONS)) {
      addRow(displayName(name), paths.empty() ? tr(STR_EOB_CONTINUE_WITH) : nullptr);
      paths.push_back(folder == "/" ? "/" + name : folder + "/" + name);
    }
  }
  selector.store(0, std::memory_order_relaxed);
  if (!paths.empty()) {
    addRow(tr(STR_EOB_HOME), nullptr);
    // One-time app setup on the render task, before the first render/route.
    resetUi();
    app.on(ACTION_ROW, &EndOfBookOptions::onRowEvent, this);
    app.setScreen(&EndOfBookOptions::listScreen, this);
  }
  // Release-publish so the main task, which gates all access on isLoaded, never
  // observes a partially built list (rowItems/rowLabels included)
  isLoaded.store(true, std::memory_order_release);
}

void EndOfBookOptions::addRow(std::string label, const char* heading) {
  if (rowCount >= MAX_ROWS) return;
  rowLabels[rowCount] = std::move(label);
  auto& item = rowItems[rowCount];
  item.label = rowLabels[rowCount].c_str();
  item.sectionHeading = heading;
  item.actionValue = static_cast<int16_t>(rowCount);
  rowCount++;
}

bool EndOfBookOptions::menuActive() const { return isLoaded.load(std::memory_order_acquire) && !paths.empty(); }

void EndOfBookOptions::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EndOfBookOptions*>(user);
  if (event.value < 0 || event.value > static_cast<int16_t>(self->paths.size())) return;
  self->selector.store(event.value, std::memory_order_relaxed);
  // The tapped row leaves this screen (open book or home); a lingering flash
  // would gray an unrelated element on the next render.
  self->app.clearTapFlash();
  self->tappedRow = event.value;
}

EndOfBookOptions::Action EndOfBookOptions::handleMenuInput(const MappedInputManager& input, std::string* openPath) {
  // Touch goes through the FreeInkApp: render() registered the row hit rects;
  // route the snapshot and let onRowEvent record the tapped row.
  tappedRow = -1;
  const auto route = routeTouch(input);
  // cppcheck can't see that route() dispatches into onRowEvent (registered via
  // app.on(ACTION_ROW, ...)), which sets tappedRow, so it flags this as always false.
  // cppcheck-suppress knownConditionTrueFalse
  if (route && tappedRow >= 0) {
    if (tappedRow < static_cast<int>(paths.size())) {
      if (openPath) {
        *openPath = paths[tappedRow];
      }
      return Action::OpenBook;
    }
    return Action::GoHome;  // "Home" row tapped
  }
  if (route.routed && app.invalidated()) {
    return Action::Redraw;
  }

  const int selectedIndex = selector.load(std::memory_order_relaxed);
  if (input.wasReleased(MappedInputManager::Button::Confirm)) {
    if (selectedIndex < static_cast<int>(paths.size())) {
      if (openPath) {
        *openPath = paths[selectedIndex];
      }
      return Action::OpenBook;
    }
    return Action::GoHome;  // "Home" entry selected
  }

  // Short-press Back returns to the last page; a long press falls through to the
  // reader's own handler (file browser). Home is reached through the list's Home entry.
  if (input.wasReleased(MappedInputManager::Button::Back) && input.getHeldTime() < ReaderUtils::GO_HOME_MS) {
    return Action::LastPage;
  }

  // Selection movement on the standard list navigation buttons (side Up/Down plus front
  // Left/Right, orientation swap included). It follows the reader's page-turn semantics
  // (press-triggered by default, release-triggered when a long-press behavior is
  // configured, same rule as ReaderUtils::detectPageTurn). This matters on entry: with
  // press-triggered turns, the press that turned the final page already fired in the
  // reader, and its release must not double-fire into this menu.
  const bool usePress = SETTINGS.longPressButtonBehavior == CrossPointSettings::OFF;
  const auto triggered = [&](const MappedInputManager::Button button) {
    return usePress ? input.wasPressed(button) : input.wasReleased(button);
  };
  const int itemCount = static_cast<int>(paths.size()) + 1;  // + "Home" entry
  if (triggered(MappedInputManager::Button::NavPrevious)) {
    selector.store(ButtonNavigator::previousIndex(selectedIndex, itemCount), std::memory_order_relaxed);
    return Action::Redraw;
  }
  if (triggered(MappedInputManager::Button::NavNext)) {
    selector.store(ButtonNavigator::nextIndex(selectedIndex, itemCount), std::memory_order_relaxed);
    return Action::Redraw;
  }
  return Action::None;
}

void EndOfBookOptions::listScreen(UiScreen& screen, void* user) {
  static_cast<EndOfBookOptions*>(user)->buildListScreen(screen);
}

void EndOfBookOptions::buildListScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(listTop), static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height) + metrics.verticalSpacing),
      static_cast<int16_t>(safe.x)});

  fui::ListProps props = makeListProps();
  props.items = rowItems;
  props.count = static_cast<uint16_t>(rowCount);
  props.selectedIndex = static_cast<int16_t>(selector.load(std::memory_order_relaxed));
  props.action = ACTION_ROW;
  screen.list(props);
}

int EndOfBookOptions::drawHeading(const Rect& safe, int top) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto line = [&](const int font, const char* text, const EpdFontFamily::Style style) {
    UITheme::drawCenteredText(renderer, safe, font, top, text, true, style);
    top += renderer.getLineHeight(font);
  };
  line(UI_10_FONT_ID, tr(STR_END_OF_BOOK), EpdFontFamily::REGULAR);
  top += metrics.verticalSpacing;

  // A landscape screen is short: one line for the title and one for the facts leave room for every row.
  const bool isShort = safe.width > safe.height;
  const int width = safe.width - 2 * TITLE_MARGIN;
  const bool titleFace = titleFont::canShow(renderer, TITLE_FONT_ID, bookTitle.c_str()) &&
                         titleFont::wordsFit(renderer, TITLE_FONT_ID, EpdFontFamily::REGULAR, bookTitle, width);
  const int font = titleFace ? TITLE_FONT_ID : UI_12_FONT_ID;
  const auto style = titleFace ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
  for (const auto& text : renderer.wrappedText(font, bookTitle.c_str(), width, isShort ? 1 : TITLE_LINES, style)) {
    line(font, text.c_str(), style);
  }
  top += metrics.verticalSpacing;
  if (isShort && !startedText.empty() && !durationText.empty()) {
    line(UI_10_FONT_ID, (startedText + "  |  " + durationText).c_str(), EpdFontFamily::REGULAR);
  } else {
    if (!startedText.empty()) line(UI_10_FONT_ID, startedText.c_str(), EpdFontFamily::REGULAR);
    if (!durationText.empty()) line(UI_10_FONT_ID, durationText.c_str(), EpdFontFamily::REGULAR);
  }
  return top + metrics.verticalSpacing * 2;
}

void EndOfBookOptions::render(GfxRenderer& renderer, const MappedInputManager& input) {
  // The button hints are at the physical front buttons, a side or top edge in the
  // rotated orientations: stay inside the safe area so nothing hides behind them.
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  if (!menuActive()) {
    drawHeading(safe, safe.y + safe.height / 4);
    return;
  }
  listTop = drawHeading(safe, safe.y + safe.height / (safe.width > safe.height ? 40 : 12));

  // The list renders through the FreeInkApp so its rows register touch hit
  // rects; renderUi re-derives the device context, picking up any rotation
  // since construction (reader menu rotate).
  renderUi();

  const auto labels = input.mapLabels(tr(STR_BACK), tr(STR_OPEN), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
