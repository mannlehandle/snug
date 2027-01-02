#include "HomeActivity.h"

#include <Bitmap.h>
#include <CoverToBmpConverter.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>
#include <Txt.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "ReadingListStore.h"
#include "RecentBooksStore.h"
#include "components/TitleFont.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookActions.h"
#include "util/BookProgress.h"
#include "util/NextReads.h"

namespace {
// Reading themes waits for the screen to settle, then leaves time between books
// for buttons and taps.
constexpr unsigned long THEME_START_MS = 2500;
constexpr unsigned long THEME_STEP_MS = 200;
constexpr unsigned long LONG_PRESS_MS = 1000;
}  // namespace

int HomeActivity::getMenuItemCount() const {
  int count = 5;  // File Browser, Library, Journal, File transfer, Settings
  if (!recentBooks.empty()) {
    count += recentBooks.size();
  }
  if (slotItem() != HomeMenuItem::NONE) {
    count++;
  }
  if (showsUpNext) count++;
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& book : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    // Skip if file no longer exists
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    // Keep the current file on its card; other recents follow Library eligibility.
    if (!recentBooks.empty() && !library::isLibraryBookFile(book.path)) continue;

    recentBooks.push_back(book);
  }
}

void HomeActivity::fillCoverGridFromLibrary(const bool suggest) {
  const size_t maxBooks = coverGridUi->maxBooks();
  if (recentBooks.size() >= maxBooks) return;
  // Keep the index and record together off the task stack; reuse for every row.
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "OOM: library index");
    return;
  }
  auto& index = reader->index;
  auto& record = reader->record;
  if (!index.open(library::libraryIndexPath())) {
    index.close();
    GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot populate cover grid from library");
      return;
    }
  }
  if (suggest && !recentBooks.empty()) {
    appendSuggestions(recentBooks, maxBooks, index, record);
    return;  // a shorter row rather than books already read
  }
  for (uint16_t row = 0; row < index.bookCount() && recentBooks.size() < maxBooks; ++row) {
    RecentBook book;
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::RecentDesc, row), record) ||
        !index.readPath(record, book.path))
      continue;
    if (std::any_of(recentBooks.begin(), recentBooks.end(),
                    [&](const RecentBook& existing) { return existing.path == book.path; }) ||
        RecentBooksStore::isMissing(book))
      continue;
    if (!index.readTitle(record, book.title) && !index.readName(record, book.title)) continue;
    index.readAuthor(record, book.author);
    if (index.ioFailed()) break;
    recentBooks.push_back(std::move(book));
  }
}

// Books whose cover could not be made this boot; not tried again on every
// return to Home.
static std::vector<std::string> gridCoverFailures;

static bool gridCoverFailed(const std::string& path) {
  return std::find(gridCoverFailures.begin(), gridCoverFailures.end(), path) != gridCoverFailures.end();
}

void HomeActivity::resolveGridCoverPaths() {
  for (auto& book : recentBooks) {
    if (gridCoverFailed(book.path)) {
      book.coverBmpPath.clear();
      continue;
    }
    if (!book.coverBmpPath.empty()) continue;
    // Constructors only derive cache paths; no metadata parsing or image generation.
    // Keep these large objects off the task stack and release each before the next book.
    if (FsHelpers::hasReflowableBookExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "OOM: EPUB thumbnail path");
        continue;
      }
      book.coverBmpPath = epub->getThumbBmpPath();
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "OOM: XTC thumbnail path");
        continue;
      }
      book.coverBmpPath = xtc->getThumbBmpPath();
    }
  }
}

void HomeActivity::loadGridCover(RecentBook& book, int height, bool& showingLoading, Rect& popupRect) {
  if (gridCoverFailed(book.path)) {
    book.coverBmpPath.clear();
    return;
  }
  if (!book.coverBmpPath.empty() && Storage.exists(UITheme::getCoverThumbPath(book.coverBmpPath, height).c_str()))
    return;

  const auto showLoadingOnce = [&] {
    if (showingLoading) return;
    showingLoading = true;
    popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    GUI.fillPopupProgress(renderer, popupRect, 0);
  };

  // Only one parser lives at a time; EPUB/XTC objects exceed the stack budget.
  if (FsHelpers::hasReflowableBookExtension(book.path)) {
    auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
    if (!epub) {
      LOG_ERR("HOME", "OOM: cover EPUB");
      return;
    }
    book.coverBmpPath = epub->getThumbBmpPath();
    const auto thumbPath = epub->getThumbBmpPath(UITheme::coverThumbPixels(height));
    if (Storage.exists(thumbPath.c_str())) return;

    const bool isTextBook = Txt::isTxtOrMd(book.path);
    const auto companionCover = isTextBook ? Txt::findCompanionCoverImage(book.path) : std::string();
    if (isTextBook && companionCover.empty()) {
      gridCoverFailures.push_back(book.path);
      book.coverBmpPath.clear();
      return;
    }

    showLoadingOnce();
    if (isTextBook) {
      epub->setupCacheDir();
      if (CoverToBmpConverter::coverFileToBmpFile(companionCover, thumbPath, UITheme::coverThumbPixels(height))) return;
    } else if (epub->generateThumbBmpFromSource(UITheme::coverThumbPixels(height))) {
      return;
    }
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
    if (!xtc) {
      LOG_ERR("HOME", "OOM: cover XTC");
      return;
    }
    book.coverBmpPath = xtc->getThumbBmpPath();
    if (Storage.exists(xtc->getThumbBmpPath(UITheme::coverThumbPixels(height)).c_str())) return;
    if (xtc->load()) {
      showLoadingOnce();
      if (xtc->generateThumbBmp(UITheme::coverThumbPixels(height))) return;
    }
  }
  gridCoverFailures.push_back(book.path);
  book.coverBmpPath.clear();
}

bool HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  bool gridChanged = false;
  bool showingLoading = false;
  Rect popupRect;

  int progress = 0;
  for (RecentBook& book : recentBooks) {
    // Generating at any height but the slot's own would rescale the dithered
    // thumb at draw time and alias badly.
    const size_t bookIndex = &book - recentBooks.data();
    const int thumbHeight = coverGridUi ? coverGridUi->thumbHeightFor(bookIndex) : coverHeight;
    if (coverGridUi) {
      const bool hadPath = !book.coverBmpPath.empty();
      const std::string thumb = hadPath ? UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight) : std::string();
      const bool ready = hadPath && Storage.exists(thumb.c_str());
      if (!ready) loadGridCover(book, thumbHeight, showingLoading, popupRect);
      gridChanged = gridChanged || showingLoading || hadPath != !book.coverBmpPath.empty();
      ++progress;
      // Each step is a panel update, so only covers that had to be made take one.
      if (showingLoading && !ready) GUI.fillPopupProgress(renderer, popupRect, progress * 100 / recentBooks.size());
      continue;
    }
    if (!book.coverBmpPath.empty()) {
      std::string coverPath = UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight);
      if (!Storage.exists(coverPath.c_str())) {
        // If epub/txt/md, try to load the metadata for title/author and cover
        if (FsHelpers::hasReflowableBookExtension(book.path)) {
          Epub epub(book.path, "/.crosspoint");
          // Skip loading css since we only need metadata here
          const bool cacheLoaded = epub.load(false, true);

          // Try to generate thumbnail image for Continue Reading card
          if (!showingLoading) {
            showingLoading = true;
            popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
          }
          GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
          // Without a book cache (e.g. after "Delete Book Cache") there is no cached metadata,
          // so read the cover location straight from the EPUB.
          bool success = cacheLoaded ? epub.generateThumbBmp(UITheme::coverThumbPixels(thumbHeight))
                                     : epub.generateThumbBmpFromSource(UITheme::coverThumbPixels(thumbHeight));
          // A cache moved from older firmware leaves the stored path stale.
          book.coverBmpPath = success ? epub.getThumbBmpPath() : "";
          RECENT_BOOKS.updateBook(book.path, book.title, book.author, book.coverBmpPath);
          coverRendered = false;
          requestUpdate();
        } else if (FsHelpers::hasXtcExtension(book.path)) {
          // Handle XTC file
          Xtc xtc(book.path, "/.crosspoint");
          if (xtc.load()) {
            // Try to generate thumbnail image for Continue Reading card
            if (!showingLoading) {
              showingLoading = true;
              popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
            }
            GUI.fillPopupProgress(renderer, popupRect, 10 + progress * (90 / recentBooks.size()));
            bool success = xtc.generateThumbBmp(UITheme::coverThumbPixels(thumbHeight));
            if (!success) {
              RECENT_BOOKS.updateBook(book.path, book.title, book.author, "");
              book.coverBmpPath = "";
            }
            coverRendered = false;
            requestUpdate();
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;
  return gridChanged;
}

void HomeActivity::onEnter() {
  Activity::onEnter();

  // Plugin System is the global opt-in. Once enabled, expose the Plugins entry
  // even when no SD plugins are installed yet so Plugin Hub can be installed
  // from inside the Plugins screen (or users can sideload plugins manually).
  hasPlugins = SETTINGS.pluginsEnabled != 0;

  const auto& metrics = UITheme::getInstance().getMetrics();
  if (UITheme::getInstance().hasCoverGridHome()) {
    // Screen-lifetime interaction tables and component properties exceed the stack budget.
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer, SETTINGS.uiTheme == CrossPointSettings::BEDSIDE
                                                                   ? CoverGridHomeUi::Layout::BEDSIDE
                                                                   : CoverGridHomeUi::Layout::GRID);
    if (!coverGridUi) LOG_ERR("HOME", "OOM: cover grid UI; using standard home");
  }
  const uint8_t row = coverGridUi && SETTINGS.uiTheme == CrossPointSettings::BEDSIDE ? SETTINGS.bedsideRow
                                                                                     : CrossPointSettings::ROW_RECENT;
  showsUpNext = row == CrossPointSettings::ROW_UP_NEXT;
  const int recentCount = coverGridUi ? coverGridUi->maxBooks() : metrics.homeRecentBooksCount;
  loadRecentBooks(row == CrossPointSettings::ROW_RECENT ? recentCount : 1);
  if (showsUpNext) refreshCurrentBook();
  hasContinueReading = !recentBooks.empty() || (showsUpNext && !READING_LIST.getCurrent().path.empty());
  if (coverGridUi) {
    if (showsUpNext) {
      appendUpNext(recentBooks, coverGridUi->maxBooks());
      coverGridUi->setRow(tr(STR_UP_NEXT), true);
      coverGridUi->setRowStartsWithCurrent(recentBooks.size() > 1 && READING_LIST.isCurrent(recentBooks[1].path));
    } else {
      const bool suggest = row == CrossPointSettings::ROW_SUGGESTED;
      if (suggest) {
        coverGridUi->setRow(tr(STR_SUGGESTED), false);
        themeIndexer = makeUniqueNoThrow<book_themes::Indexer>();
        nextThemeStep = millis() + THEME_START_MS;
      }
      fillCoverGridFromLibrary(suggest);
    }
    resolveGridCoverPaths();
    const HomeMenuItem slot = slotItem();
    coverGridUi->begin(
        recentBooks, slot == HomeMenuItem::PLUGINS ? CoverGridHomeUi::SlotTab::PLUGINS : CoverGridHomeUi::SlotTab::NONE,
        hasContinueReading);
  } else if (hasContinueReading &&
             (SETTINGS.uiTheme == CrossPointSettings::LYRA || SETTINGS.uiTheme == CrossPointSettings::COVER_GRID ||
              SETTINGS.uiTheme == CrossPointSettings::BEDSIDE)) {
    continueReadingProgress = loadBookProgress(recentBooks.front().path);
  }

  const auto base = static_cast<int>(recentBooks.size());
  selectorIndex = initialMenuItem == HomeMenuItem::NONE ? 0 : base + menuItemToIndex(initialMenuItem, slotItem());

  // Trigger first update
  requestUpdate();
}

void HomeActivity::onExit() {
  Activity::onExit();

  coverGridUi.reset();
  themeIndexer.reset();

  // Free the stored cover buffer if any
  freeCoverBuffer();
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  coverBufferInverted = display.isInverted();
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::loop() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  const int menuCount = getMenuItemCount();
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (themeIndexer && (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.wasTouchActivity())) {
    nextThemeStep = millis() + THEME_START_MS;
  }

  auto activateSelection = [this] {
    if (selectorIndex < recentBooks.size()) {
      onRecentBookSelected(recentBooks[selectorIndex].path);
      return;
    }
    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());
    switch (indexToMenuItem(menuIndex, slotItem())) {
      case HomeMenuItem::FILE_BROWSER:
        onFileBrowserOpen();
        break;
      case HomeMenuItem::LIBRARY:
        onLibraryOpen();
        break;
      case HomeMenuItem::JOURNAL:
        activityManager.goToJournal();
        break;
      case HomeMenuItem::PLUGINS:
        onPluginsOpen();
        break;
      case HomeMenuItem::FILE_TRANSFER:
        onFileTransferOpen();
        break;
      case HomeMenuItem::SETTINGS_MENU:
        onSettingsOpen();
        break;
      case HomeMenuItem::NONE:
        if (showsUpNext) activityManager.goToUpNext();
        break;
      default:
        break;
    }
  };

  // Cover grid home splits navigation by button group (see below); the flat
  // next/previous cycle is for the classic list home only.
  if (!coverGridUi) {
    buttonNavigator.onNext([this, menuCount] {
      selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
      requestUpdate();
    });

    buttonNavigator.onPrevious([this, menuCount] {
      selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
      requestUpdate();
    });
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
    requestUpdate();
    return;
  }

  if (selectorIndex < static_cast<int>(recentBooks.size()) &&
      mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, LONG_PRESS_MS)) {
    showBookOptions(selectorIndex);
    return;
  }

  // Back is otherwise unused on the home menu: open the most recently read
  // book directly (recentBooks is most-recent-first and already pruned of
  // files missing from the SD card).
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && hasContinueReading && !recentBooks.empty()) {
    onRecentBookSelected(recentBooks[0].path);
    return;
  }

  if (coverGridUi) {
    bool held = false;
    const int touched = coverGridUi->selectedAction(mappedInput, held);
    if (held) {
      if (touched >= 0 && touched < static_cast<int>(recentBooks.size())) showBookOptions(touched);
      return;
    }
    if (touched >= 0 && touched < menuCount) {
      selectorIndex = touched;
      activateSelection();
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      activateSelection();
      return;
    }
    // Side page buttons walk the covers, front Left/Right walk the tabs
    // (selectorIndex is flat: books first, then the tab items). A press while
    // selection sits in the other band jumps into this band first.
    const int bookCount = static_cast<int>(recentBooks.size());
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      int idx = selectorIndex - base;
      if (idx < 0 || idx >= count) {
        idx = dir > 0 ? 0 : count - 1;
      } else {
        idx = (idx + count + dir) % count;
      }
      selectorIndex = base + idx;
      requestUpdate();
    };
    if (coverGridUi->walksAllItems()) {
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [this, menuCount] {
        selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
        requestUpdate();
      });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [this, menuCount] {
        selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
        requestUpdate();
      });
    } else if (!coverGridUi->walksRows()) {
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                           [&cycleBand, bookCount] { cycleBand(0, bookCount, -1); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                           [&cycleBand, bookCount] { cycleBand(0, bookCount, +1); });
    }
    if (coverGridUi->walksRows()) {
      const auto move = [this](const int next) {
        selectorIndex = next;
        requestUpdate();
      };
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                           [&] { move(coverGridUi->nextRow(selectorIndex, -1)); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                           [&] { move(coverGridUi->nextRow(selectorIndex, 1)); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left},
                                           [&] { move(coverGridUi->nextInRow(selectorIndex, -1)); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right},
                                           [&] { move(coverGridUi->nextInRow(selectorIndex, 1)); });
    } else {
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &cycleBand] {
        const int bookCount = static_cast<int>(recentBooks.size());
        cycleBand(bookCount, getMenuItemCount() - bookCount, -1);
      });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &cycleBand] {
        const int bookCount = static_cast<int>(recentBooks.size());
        cycleBand(bookCount, getMenuItemCount() - bookCount, +1);
      });
    }
    if (themeIndexer && recentsLoaded && static_cast<long>(millis() - nextThemeStep) >= 0 && !gpio.rawInputActive()) {
      if (!themeIndexer->step()) themeIndexer.reset();
      nextThemeStep = millis() + THEME_STEP_MS;
    }
    return;
  }

  // Match the rendered cover grid, which lays tiles inside getContentArea()
  // (origin content.x + contentSidePadding, span content.width). Using
  // screen-relative getScreenWidth()/contentSidePadding here offset the touch
  // targets from the drawn covers by content.x on bezel-inset panels (EEGO A4).
  const Rect content = UITheme::getInstance().getContentArea(renderer);
  const int coverColumnCount = std::max(1, metrics.homeRecentBooksCount);
  const int recentCount = std::min(static_cast<int>(recentBooks.size()), coverColumnCount);
  const int coverColumnWidth = (content.width - 2 * metrics.contentSidePadding) / coverColumnCount;
  int heldX = 0;
  int heldY = 0;
  if (mappedInput.wasScreenLongPress(heldX, heldY)) {
    const int column = heldX - content.x - metrics.contentSidePadding;
    const int row = heldY - metrics.homeTopPadding;
    if (column >= 0 && column < recentCount * coverColumnWidth && row >= 0 && row < metrics.homeCoverTileHeight) {
      haptic_feedback::touchAction(true);
      showBookOptions(column / coverColumnWidth);
    }
    return;
  }
  int touchedBook = -1;
  const auto coverTouch = mappedInput.colTouch(touchedBook, content.x + metrics.contentSidePadding, coverColumnWidth,
                                               recentCount, metrics.homeTopPadding,
                                               metrics.homeTopPadding + metrics.homeCoverTileHeight, coverColumnWidth);
  if (coverTouch != MappedInputManager::RowTouch::None) {
    // No touch-down highlight: repainting it cost a full panel refresh before
    // the tap's own. The tap selects and activates in one refresh.
    if (coverTouch != MappedInputManager::RowTouch::Down) {
      selectorIndex = touchedBook;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  const int menuTop = metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset;
  const int renderedMenuCount =
      menuCount - (metrics.homeContinueReadingInMenu ? 0 : static_cast<int>(recentBooks.size()));
  int menuRow = -1;
  // Row height from the theme, not the metrics table: RoundedRaff draws
  // font-derived rows and the touch grid must match the visuals exactly.
  const int menuRowHeight = GUI.getMenuRowHeight(renderer);
  const auto menuTouch =
      mappedInput.rowTouch(menuRow, menuTop, GUI.getMenuRowStep(renderer, menuTop, renderedMenuCount),
                           renderedMenuCount, 0, INT32_MAX, menuRowHeight);
  if (menuTouch != MappedInputManager::RowTouch::None) {
    const int touchedIndex =
        metrics.homeContinueReadingInMenu ? menuRow : menuRow + static_cast<int>(recentBooks.size());
    if (menuTouch != MappedInputManager::RowTouch::Down) {  // no touch-down highlight, as above
      selectorIndex = touchedIndex;
      haptic_feedback::touchAction();
      activateSelection();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection();
  }
}

void HomeActivity::render(RenderLock&&) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  // Content columns clear the bezel insets on rounded panels. The header
  // self-insets in drawHeader, so only the cover/menu need it here.
  const Rect content = UITheme::getInstance().getContentArea(renderer);

  renderer.clearScreen();
  if (coverGridUi) {
    const auto drawGrid = [&] {
      renderer.clearScreen();
      coverGridUi->setSelection(selectorIndex);
      UITheme::getInstance().drawCoverGridHome(*coverGridUi);
      // Front Left/Right walk the tabs, so their hints read Left/Right; the
      // side page buttons (unhinted) walk the covers.
      const auto labels = mappedInput.mapLabels(hasContinueReading ? tr(STR_RESUME) : "", tr(STR_SELECT),
                                                tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      if (!metrics.cards) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    };
    drawGrid();
    // Slot heights are recorded during the draw above; a change (first layout
    // pass, orientation switch) means the paths must point at those sizes and
    // any missing thumbs must be generated. Resolve the covers before the
    // panel is touched and redraw into the framebuffer, so Home paints once
    // instead of three e-ink refreshes (placeholder, placeholder, covers).
    const bool heightChanged = coverGridUi->takeThumbHeightChanged();
    if (heightChanged) recentsLoaded = false;
    // Redraw only when the covers changed: the draw above already used them.
    if (!recentsLoaded && !recentsLoading && (loadRecentCovers(CoverGridHomeUi::THUMB_HEIGHT) || heightChanged)) {
      coverGridUi->refreshCoverPaths();
      drawGrid();
      if (coverGridUi->takeThumbHeightChanged()) {
        coverGridUi->refreshCoverPaths();
        recentsLoaded = false;
        requestUpdate();
      }
    }
    renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH
                                                                   : HalDisplay::FAST_REFRESH);
    firstRenderDone = true;
    return;
  }
  // A cover snapshot from the other output polarity holds the other byte form (night mode keeps images pre-inverted so
  // they stay positive): pasting it back after a theme switch showed the cover as a negative. Redraw it instead.
  if (coverBufferStored && coverBufferInverted != display.isInverted()) {
    freeCoverBuffer();
    coverRendered = false;
  }
  bool bufferRestored = coverRendered && coverBufferStored && restoreCoverBuffer();
#if CROSSPOINT_GRAY_UI
  // A snapshot that cannot be pasted back (taken without the gray levels a
  // gray frame needs) is dropped, so the theme draws the cover from its file.
  if (coverRendered && coverBufferStored && !bufferRestored) {
    freeCoverBuffer();
    coverRendered = false;
  }
#endif

  // Band spans topPadding..homeTopPadding: the cover tile starts at the fixed
  // homeTopPadding, so the height must shrink by topPadding or the band (and a
  // centered title, e.g. RoundedRaff's book title) sinks into the tile.
  // Home is the stack root: no back button in its header.
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding - metrics.topPadding},
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr,
                 nullptr, false);

  // Record the tile rect so storeCoverBuffer (called from the theme) knows
  // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
  // instead of the 48 KB full framebuffer the previous bind captured.
  coverRectX = content.x;
  coverRectY = metrics.homeTopPadding;
  coverRectW = content.width;
  coverRectH = metrics.homeCoverTileHeight;

  GUI.drawRecentBookCover(renderer, Rect{content.x, metrics.homeTopPadding, content.width, metrics.homeCoverTileHeight},
                          recentBooks, selectorIndex, coverRendered, coverBufferStored, bufferRestored,
                          std::bind(&HomeActivity::storeCoverBuffer, this), continueReadingProgress);

  // Build menu items dynamically
  std::vector<const char*> menuItems = {tr(STR_BROWSE_FILES), tr(STR_LIBRARY), tr(STR_JOURNAL), tr(STR_FILE_TRANSFER),
                                        tr(STR_SETTINGS_TITLE)};
  std::vector<UIIcon> menuIcons = {Folder, Library, Quill, Transfer, Settings};

  if (slotItem() != HomeMenuItem::NONE) {
    menuItems.insert(menuItems.begin() + 3, tr(STR_PLUGINS));
    menuIcons.insert(menuIcons.begin() + 3, Plugins);
  }

  if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    // Insert Continue Reading at the top if enabled in theme
    menuItems.insert(menuItems.begin(), tr(STR_CONTINUE_READING));
    menuIcons.insert(menuIcons.begin(), Book);
  }

  GUI.drawButtonMenu(
      renderer,
      Rect{content.x, metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset, content.width,
           pageHeight - (metrics.headerHeight + metrics.homeTopPadding + metrics.verticalSpacing +
                         metrics.homeMenuTopOffset + metrics.buttonHintsHeight)},
      static_cast<int>(menuItems.size()),
      metrics.homeContinueReadingInMenu ? selectorIndex : selectorIndex - recentBooks.size(),
      [&menuItems](int index) { return std::string(menuItems[index]); },
      [&menuIcons](int index) { return menuIcons[index]; });

  const auto labels = mappedInput.mapLabels(recentBooks.empty() ? "" : tr(STR_RESUME), tr(STR_SELECT), tr(STR_DIR_UP),
                                            tr(STR_DIR_DOWN));
  if (!metrics.cards) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer(cleanInitialRefresh && !firstRenderDone ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH);

  firstRenderDone = true;
  if (!recentsLoaded && !recentsLoading) {
    recentsLoading = true;
    const int themeThumbHeight = GUI.homeCoverThumbHeight(renderer);
    loadRecentCovers(themeThumbHeight > 0 ? themeThumbHeight : metrics.homeCoverHeight);
  }
}

void HomeActivity::onRecentBookSelected(const std::string& path) { activityManager.goToReader(path); }

void HomeActivity::showBookOptions(const int index) {
  // Not the whole record: the render task may be filling in its cover path.
  RecentBook book;
  book.path = recentBooks[index].path;
  book.title = recentBooks[index].title;
  book.author = recentBooks[index].author;
  const bool read = isBookRead(book.path);
  const bool current = READING_LIST.isCurrent(book.path);
  const bool listed = READING_LIST.contains(book.path);
  enum class Choice : uint8_t { Current, AddNext, RemoveNext, Read, Unread, Info };
  std::vector<Choice> choices;
  std::vector<const char*> options;
  const auto offer = [&](const bool available, const Choice choice, const char* label) {
    if (!available) return;
    choices.push_back(choice);
    options.push_back(label);
  };
  // A full list has no room for the book that would stop being current.
  offer(showsUpNext && !current && !read && (listed || !READING_LIST.isFull()), Choice::Current, tr(STR_MAKE_CURRENT));
  offer(!current && !listed && !read && !READING_LIST.isFull(), Choice::AddNext, tr(STR_UP_NEXT_ADD_THIS));
  offer(listed, Choice::RemoveNext, tr(STR_UP_NEXT_REMOVE));
  offer(!read, Choice::Read, tr(STR_MARK_READ));
  offer(read, Choice::Unread, tr(STR_MARK_UNREAD));
  offer(true, Choice::Info, tr(STR_BOOK_INFO));
  optionPopup.show(titleFont::shortTitle(book.title).c_str(), options.data(), static_cast<int>(options.size()), 0,
                   [this, book, choices](const int picked) {
                     if (choices[picked] == Choice::Info) {
                       showBookInfo(book);
                       return;
                     }
                     bool done = true;
                     {
                       RenderLock lock(*this);
                       switch (choices[picked]) {
                         case Choice::Current:
                           setCurrentBook(book.path, book.title, book.author);
                           break;
                         case Choice::AddNext:
                           READING_LIST.add(book.path, book.title, book.author);
                           break;
                         case Choice::RemoveNext:
                           READING_LIST.removeByPath(book.path);
                           break;
                         case Choice::Read:
                           GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
                           done = markBookRead(book.path);
                           break;
                         case Choice::Unread:
                           done = markBookUnread(book.path);
                           break;
                         case Choice::Info:
                           break;
                       }
                     }
                     if (!done) {
                       requestUpdate();
                       activityManager.showNotice(StrId::STR_FILE_OPEN_FAILED);
                       return;
                     }
                     activityManager.goHome();  // every row can have changed
                   });
  requestUpdate();
}

void HomeActivity::showBookInfo(const RecentBook& book) {
  std::unique_ptr<DetailsActivity> details;
  {
    RenderLock lock(*this);
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    details = makeUniqueNoThrow<DetailsActivity>(renderer, mappedInput, bookInfo(book.path, book.title, book.author));
  }
  if (!details) {
    LOG_ERR("HOME", "OOM: book info");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(details), [this, path = book.path](const ActivityResult& result) {
    if (!result.isCancelled) {
      onRecentBookSelected(path);
      return;
    }
    requestUpdate();
  });
}

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onPluginsOpen() { activityManager.goToPlugins(); }
