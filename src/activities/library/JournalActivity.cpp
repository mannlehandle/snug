#include "JournalActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "components/TitleFont.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"
#include "sync/ReadingSessionLog.h"
#include "util/BookHistory.h"
#include "util/ReadingTime.h"

namespace fui = freeink::ui;

namespace {
constexpr char READ_FOLDER[] = "/read/";
constexpr uint8_t QUOTE_LINES = 3;
constexpr char SEPARATOR[] = " \u00B7 ";
}  // namespace

JournalActivity::JournalActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiTabListActivity("Journal", renderer, mappedInput, /*wantsTouchLongPress=*/true) {
  tabPillMaxPad = 16;
}

void JournalActivity::onEnter() {
  RenderLock lock(*this);
  UiTabListActivity::onEnter();
  highlights.load([this] { GUI.drawPopup(renderer, tr(STR_LOADING_POPUP)); });
  windowFirst = -1;
  ignoreConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  requestUpdate();
}

const char* JournalActivity::headerTitle() const { return tr(STR_JOURNAL); }

const char* JournalActivity::tabLabel(const int index) const {
  return index == DIARY ? tr(STR_JOURNAL_DIARY) : tr(STR_JOURNAL_HIGHLIGHTS);
}

int JournalActivity::listCount() const { return static_cast<int>(tab == DIARY ? diary.count() : highlights.count()); }

void JournalActivity::loadDiary() {
  diaryLoaded = true;
  if (!diary.begin()) return;
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  const bool read = readingSessionLog::forEach([this](const readingSessionLog::Session& session) {
    const auto start = static_cast<time_t>(session.start);
    struct tm date{};
    localtime_r(&start, &date);
    std::string title = titleFont::shortTitle(session.title);
    if (title.empty()) {
      title = session.path;
      title.erase(0, title.find_last_of('/') + 1);
    }
    if (title.empty()) return;
    diary.add(date, session.seconds, title.c_str(),
              session.fromBp < BookHistory::FINISHED_BP && session.toBp >= BookHistory::FINISHED_BP);
  });
  if (!read) LOG_ERR("JRNL", "cannot read the session log");
}

void JournalActivity::selectTab(const int index) {
  {
    RenderLock lock(*this);
    tab = index;
    if (tab == DIARY && !diaryLoaded) loadDiary();
    windowFirst = -1;
    activeNav().selected = 0;
    activeNav().top = 0;
  }
  requestUpdate();
}

void JournalActivity::onTabAction(const int index) {
  app.clearTapFlash();
  if (index != tab) selectTab(index);
}

void JournalActivity::stepTab(const int direction) { selectTab((tab + (direction > 0 ? 1 : TABS - 1)) % TABS); }

void JournalActivity::activateIndex(const int index) {
  if (tab != HIGHLIGHTS || optionPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  enum class Choice : uint8_t { Read, Open, Delete };
  const char* options[] = {tr(STR_JOURNAL_READ), tr(STR_JOURNAL_OPEN_BOOK), tr(STR_DELETE)};
  optionPopup.show(tr(STR_TOOL_HIGHLIGHT), highlights.bookTitle(index).c_str(), options, 3, 0,
                   [this, index](const int picked) {
                     if (static_cast<Choice>(picked) == Choice::Read) {
                       readHighlight(index);
                     } else if (static_cast<Choice>(picked) == Choice::Open) {
                       openBook(index);
                     } else {
                       confirmDelete(index);
                     }
                   });
  requestUpdate();
}

// A moved book keeps its highlights, but they still name its old place.
std::string JournalActivity::findBook(const int index) const {
  const auto isIt = [&](const std::string& path) {
    return !path.empty() && highlights.isFrom(index, path) && Storage.exists(path.c_str());
  };
  const std::string saved = highlights.savedBookPath(index);
  if (isIt(saved)) return saved;
  const std::string read = READ_FOLDER + saved.substr(saved.find_last_of('/') + 1);
  if (isIt(read)) return read;
  for (const auto& book : RECENT_BOOKS.getBooks()) {
    if (isIt(book.path)) return book.path;
  }
  library::LibraryIndexFile library;
  if (!library.open(library::libraryIndexPath())) return {};
  library::ClixRecord record{};
  std::string path;
  for (uint16_t i = 0; i < library.bookCount(); ++i) {
    if (library.readRecord(i, record) && library.readPath(record, path) && highlights.isFrom(index, path)) break;
    path.clear();
  }
  library.close();
  return isIt(path) ? path : std::string();
}

void JournalActivity::openBook(const int index) {
  const std::string path = findBook(index);
  if (path.empty()) {
    activityManager.showNotice(StrId::STR_JOURNAL_BOOK_GONE);
  } else {
    onSelectBook(path);
  }
}

void JournalActivity::present() {
  if (!behindPopup) UiTabListActivity::present();
}

void JournalActivity::readHighlight(const int index) {
  std::string text;
  if (!highlights.readText(index, text)) {
    activityManager.showNotice(StrId::STR_FILE_OPEN_FAILED);
    return;
  }
  auto page = makeUniqueNoThrow<DictionaryDefinitionActivity>(renderer, mappedInput, highlights.bookTitle(index),
                                                              std::move(text));
  if (!page) {
    LOG_ERR("JRNL", "OOM: highlight");
    return;
  }
  startActivityForResult(std::move(page), [this](const ActivityResult&) { requestUpdate(); });
}

void JournalActivity::confirmDelete(const int index) {
  RenderLock lock(*this);
  behindPopup = true;
  const char* options[] = {tr(STR_CANCEL), tr(STR_DELETE)};
  optionPopup.show(tr(STR_JOURNAL_DELETE_CONFIRM), options, 2, 0, [this, index](const int picked) {
    if (picked != 1) return;
    bool removed = false;
    {
      RenderLock lock(*this);
      removed = highlights.remove(index, [this] { GUI.drawPopup(renderer, tr(STR_LOADING_POPUP)); });
      windowFirst = -1;
      activeNav().selected = std::min<int>(activeNav().selected, listCount());
    }
    if (!removed) activityManager.showNotice(StrId::STR_JOURNAL_DELETE_FAILED);
  });
  requestUpdate();
}

bool JournalActivity::handleCustomInput() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return true;
  if (ignoreConfirmRelease && mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    ignoreConfirmRelease = false;
    return true;
  }
  return false;
}

bool JournalActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onBackButton();
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (ringPos() == 0) {
      stepTab(1);
    } else {
      activateIndex(ringPos() - 1);
    }
    return true;
  }
  return false;
}

void JournalActivity::onBackButton() {
  if (ringPos() > 0 && !mappedInput.hasTouch()) {
    moveRingTo(0);
  } else {
    onGoHome();
  }
}

void JournalActivity::readHighlightRows(const int first) {
  if (first == windowFirst) return;
  windowFirst = first;
  windowCount = std::min(ROW_WINDOW, listCount() - first);
  for (int row = 0; row < windowCount; ++row) {
    const int index = first + row;
    auto& quote = quotes[row];
    if (!highlights.readPreview(index, quote.data(), quote.size())) LOG_ERR("JRNL", "cannot read highlight %d", index);
    details[row] = titleFont::shortTitle(highlights.bookTitle(index));
    char chapter[CLIPPING_CHAPTER_TITLE_MAX];
    if (highlights.readChapter(index, chapter) && chapter[0] != '\0') details[row] += SEPARATOR + std::string(chapter);
    fui::ListItem item;
    item.label = quote.data();
    item.subtitle = details[row].c_str();
    item.actionValue = static_cast<int16_t>(index);
    items[row] = item;
  }
}

void JournalActivity::listRows(UiScreen& screen, fui::ListProps& props) {
  props.items = items.data();
  props.itemsWindowFirst = static_cast<uint16_t>(windowFirst);
  props.itemsWindowCount = static_cast<uint16_t>(windowCount);
  screen.list(props);
}

void JournalActivity::buildHighlights(UiScreen& screen) {
  if (listCount() == 0) {
    screen.centeredText(tr(STR_JOURNAL_NO_HIGHLIGHTS));
    return;
  }
  fui::ListProps props = makeListProps();
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.rowGap = std::max<int16_t>(screen.theme().listRowGap, 10);
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = QUOTE_LINES;
  syncTabListViewport(screen, props);
  readHighlightRows(props.topIndex);
  // The title face has no fallback, so it needs every letter on the page.
  const bool titleFace = std::all_of(quotes.begin(), quotes.begin() + windowCount, [this](const auto& quote) {
    return titleFont::canShow(renderer, TITLE_SMALL_FONT_ID, quote.data());
  });
  if (titleFace) props.labelText.font = titleFont::SMALL_SLOT;
  listRows(screen, props);
}

void JournalActivity::buildDiary(UiScreen& screen) {
  if (listCount() == 0) {
    screen.centeredText(tr(STR_JOURNAL_NO_DIARY));
    return;
  }
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const fui::Rect monthBand = screen.takeTop(static_cast<int16_t>(lineHeight + metrics.verticalSpacing));

  fui::ListProps props = makeListProps();
  props.count = static_cast<uint16_t>(listCount());
  props.headerUnderline = false;
  syncTabListViewport(screen, props);

  windowFirst = props.topIndex;
  windowCount = std::min(ROW_WINDOW, listCount() - windowFirst);
  for (int row = 0; row < windowCount; ++row) {
    const int index = windowFirst + row;
    const auto& entry = diary.entry(index);
    fui::ListItem item;
    if (row == 0 || !(entry.date == diary.entry(index - 1).date)) {
      headings[row] = calendarDate(entry.date.year, entry.date.month, entry.date.day);
      item.sectionHeading = headings[row].c_str();
    }
    details[row] = shortDuration(std::max<uint32_t>(1, entry.seconds / 60));
    if (entry.finished) details[row] += SEPARATOR + std::string(tr(STR_BOOK_FINISHED));
    item.label = diary.title(index).c_str();
    item.subtitle = details[row].c_str();
    item.icon = listIconFor(UIIcon::Book, 32);
    item.actionValue = static_cast<int16_t>(index);
    items[row] = item;
  }

  // What the month at the top of the page came to.
  const auto& date = diary.entry(windowFirst).date;
  if (const auto* month = diary.month(date.year, date.month)) {
    const std::string line = monthOfReading(month->month, month->seconds / 60, month->finished);
    const auto shown =
        renderer.truncatedText(UI_10_FONT_ID, line.c_str(), monthBand.width - 2 * metrics.contentSidePadding);
    const int width = renderer.getTextWidth(UI_10_FONT_ID, shown.c_str());
    renderer.drawText(UI_10_FONT_ID, monthBand.x + (monthBand.width - width) / 2, monthBand.y, shown.c_str());
  }
  listRows(screen, props);
}

void JournalActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  buildTabBar(screen);
  if (tab == DIARY) {
    buildDiary(screen);
  } else {
    buildHighlights(screen);
  }
}

void JournalActivity::drawFooter() {
  const bool onTabs = ringPos() == 0;
  const char* confirm = onTabs ? tr(STR_TOGGLE) : tab == HIGHLIGHTS ? tr(STR_OPEN) : "";
  const auto labels =
      mappedInput.mapLabels(onTabs ? tr(STR_HOME) : tr(STR_BACK), confirm, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void JournalActivity::render(RenderLock&& lock) {
  // A second popup needs the page drawn again, or the first would show around it.
  if (behindPopup) {
    UiTabListActivity::render(std::move(lock));
    behindPopup = false;
  }
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiTabListActivity::render(std::move(lock));
}
