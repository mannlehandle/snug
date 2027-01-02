#pragma once

#include <BoardConfig.h>

#include <array>
#include <string>
#include <vector>

#include "HomeCoverCache.h"
#include "RecentBooksStore.h"
#include "UiAppHost.h"
#include "components/bars/tab-bar.h"
#include "components/media/book-card.h"
#include "components/media/cover-grid.h"

class CoverGridHomeUi final : public UiAppHost {
 public:
  static constexpr int THUMB_HEIGHT = 400;
  static constexpr int GRID_COLUMNS = 3;
  static constexpr int GRID_ROWS = 2;
  static constexpr int MAX_BOOKS = 1 + GRID_COLUMNS * GRID_ROWS;
  static_assert(MAX_BOOKS <= HomeCoverCache::MAX_COVERS);
  // What the fourth tab opens; NONE hides it.
  enum class SlotTab : uint8_t { NONE, PLUGINS };

  // Bedside: the current book large, a row of smaller covers beneath it.
  enum class Layout : uint8_t { GRID, BEDSIDE };

  CoverGridHomeUi(GfxRenderer& renderer, Layout layout);
  // Long, narrow screens get fewer, larger covers in the Bedside row.
  bool tallScreen() const { return renderer.getScreenHeight() * 2 > renderer.getScreenWidth() * 3; }
  int bedsideRowBooks() const { return tallScreen() ? 3 : 4; }
  int maxBooks() const { return layout == Layout::BEDSIDE ? 1 + bedsideRowBooks() : MAX_BOOKS; }
  // Bedside on a touch reader, which may have no Left/Right: Up/Down walk every item.
  bool walksAllItems() const { return layout == Layout::BEDSIDE && BoardConfig::hasTouch(); }
  // Bedside on a button reader: Up/Down change row, Left/Right move along it.
  bool walksRows() const { return layout == Layout::BEDSIDE && !BoardConfig::hasTouch(); }
  int nextRow(int from, int direction) const;
  int nextInRow(int from, int direction) const;
  void begin(const std::vector<RecentBook>& books, SlotTab slotTab, bool hasContinueReading);
  // Bedside only, before begin(): a caption over the row, and whether it opens a
  // list (the item after the menu), which also fills the row's first gap with a "+".
  void setRow(const char* caption, bool opensList) {
    rowCaption = caption;
    rowOpensList = opensList;
  }
  // Bedside only: the row opens with the book being read, under its own caption.
  void setRowStartsWithCurrent(bool starts) { rowStartsWithCurrent = starts; }
  void refreshCoverPaths();
  void setSelection(int selection) {
    cursorUsed = cursorUsed || (selectionSeen && selection != selected);
    selectionSeen = true;
    selected = selection;
  }
  // The item tapped or held, or -1. Only books can be held.
  int selectedAction(const MappedInputManager& input, bool& held);
  // Exact generation height of a book's slot, recorded during draw: one size
  // for the whole grid, two for Bedside (current book, row). Thumbs must be generated at the drawn size: rescaling a
  // dithered 1-bit image aliases badly.
  int thumbHeightFor(size_t index) const;
  bool takeThumbHeightChanged();

 private:
  static void screenFn(UiScreen& screen, void* user);
  static void onAction(const freeink::ui::ActionEvent& event, void* user);
  void draw(UiScreen& screen);
  void drawHeaderBand();
  void drawEmpty(UiScreen& screen);
  void drawCurrent(UiScreen& screen, freeink::ui::Rect rect, int coverRowHeight);
  void drawGrid(UiScreen& screen);
  freeink::ui::Rect layoutGrid(freeink::ui::Rect rect);
  void drawTabs(UiScreen& screen, freeink::ui::Rect rect);
  bool paintFramedCover(freeink::ui::DrawTarget& target, freeink::ui::Rect rect, size_t index);
  void refreshCoverPath(size_t index);
  void noteThumbHeights(int firstHeight, int otherHeight);

  // BedsideHome.cpp
  void drawBedside(UiScreen& screen);
  void drawBedsideCurrent(UiScreen& screen, freeink::ui::Rect area, freeink::ui::Rect slot);
  // Returns the frame, fitted to the art.
  freeink::ui::Rect drawBedsideCover(freeink::ui::Rect slot, size_t index, bool centered);
  void drawBedsideRow(UiScreen& screen, freeink::ui::Rect rect, int slotWidth);
  void drawBedsideNav(UiScreen& screen, freeink::ui::Rect rect);
  // Which icon the nav item at `index` shows (the slot tab can be hidden).
  const uint8_t* navIcon(int index) const;
  int navCount() const { return slotTab == SlotTab::NONE ? 5 : 6; }
  bool showsCursor() const;

  HomeCoverCache coverCache;
  GfxRenderer& renderer;
  const std::vector<RecentBook>* books = nullptr;
  std::array<std::string, MAX_BOOKS> coverPaths;
  const Layout layout;
  std::array<int, 2> thumbHeights{};           // first book, other books
  std::array<int16_t, MAX_BOOKS> artWidths{};  // Bedside fits each frame to its art
  bool selectionSeen = false;                  // the first selection is where Home opened, not a move
  bool cursorUsed = false;
  bool thumbHeightChanged = false;
  int selected = 0;
  int pending = -1;
  bool pendingHeld = false;
  int progress = -1;
  const char* rowCaption = nullptr;
  bool rowOpensList = false;
  bool rowStartsWithCurrent = false;
  SlotTab slotTab = SlotTab::NONE;
  char progressText[12]{};
  // Component styles and interaction tables stay off the render task's stack.
  freeink::ui::BookCardProps card;
  freeink::ui::CoverGridProps grid;
  freeink::ui::Rect gridBounds{};
  freeink::ui::TabBarProps tabs;
  std::array<freeink::ui::TabItem, 6> tabItems;
};
