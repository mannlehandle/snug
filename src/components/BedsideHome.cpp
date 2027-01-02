// The Bedside home screen: the current book beside its title and
// progress, a row of smaller covers, and a quiet menu below a hairline.
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Utf8.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <string>

#include "CoverGridHomeUi.h"
#include "CrossPointSettings.h"
#include "TitleFont.h"
#include "UITheme.h"
#include "fontIds.h"

namespace fui = freeink::ui;
using titleFont::canShow;
using titleFont::shortTitle;
using titleFont::wordsFit;
namespace {
constexpr fui::ActionId SELECT = 1;
constexpr int SIDE_MARGIN = 32;
constexpr int COLUMN_GAP = 26;  // cover to title column
constexpr int ROW_GAP = 20;     // between the small covers
constexpr int SHADOW = 4;
constexpr int ICON_SIZE = 32;
constexpr int HAIRLINE_WIDTH = 72;
constexpr int MOUNTAIN_MIN = 60;  // the progress mountain beside a long title
constexpr int TITLE_LINES = 5;
// Cover slots are 3:4, the shape of most covers made for e-readers.
constexpr int slotHeight(const int width) { return width * 4 / 3; }

fui::Rect grow(const fui::Rect rect, const int by) {
  return fui::Rect{static_cast<int16_t>(rect.x - by), static_cast<int16_t>(rect.y - by),
                   static_cast<int16_t>(rect.width + 2 * by), static_cast<int16_t>(rect.height + 2 * by)};
}

fui::Rect makeRect(const int x, const int y, const int width, const int height) {
  return fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width),
                   static_cast<int16_t>(height)};
}

// The mountain below is laid out in thousandths of its width and height, from the top left.
struct Point {
  int x;
  int y;
};
constexpr Point RIDGE[] = {{0, 1000}, {175, 648}, {255, 741}, {415, 407},  {478, 463},
                           {676, 0},  {782, 296}, {831, 241}, {1000, 1000}};

constexpr int xAt(const Point from, const Point to, const int y) {
  return from.x + (to.x - from.x) * (y - from.y) / (to.y - from.y);
}

// The sun is on the left, so the right side of every peak is in shade.
bool inShade(const int x, const int y) {
  // The edge of the shade zigzags down from the summit, like a ridge.
  constexpr int ZIGZAG = 230;
  const int along = y % ZIGZAG * 1000 / ZIGZAG;
  const int zigzag = (along < 700 ? along * 10 / 7 : (1000 - along) * 10 / 3) * 75 / 1000 - 20;
  if (x > xAt(RIDGE[5], {720, 1000}, y) + zigzag) return true;
  const auto between = [&](const Point peak, const int peakFoot, const Point dip, const int dipFoot) {
    return y > peak.y && x > xAt(peak, {peakFoot, 1000}, y) && x < xAt(dip, {dipFoot, 1000}, std::max(y, dip.y));
  };
  return between(RIDGE[1], 190, RIDGE[2], 330) || between(RIDGE[3], 440, RIDGE[4], 610);
}

// The book as a mountain that fills from its foot as the reader climbs, under a
// snowcap that is gone by the last page.
void drawMountain(const GfxRenderer& renderer, const fui::Rect rect, const int percent) {
  const int right = rect.width - 1;
  const int foot = rect.height - 1;
  const int snowLine = foot * (100 - std::clamp(percent, 0, 100)) / 100;
  for (size_t i = 1; i < std::size(RIDGE); ++i) {
    const int fromX = right * RIDGE[i - 1].x / 1000;
    const int toX = right * RIDGE[i].x / 1000;
    const int fromY = foot * RIDGE[i - 1].y / 1000;
    const int toY = foot * RIDGE[i].y / 1000;
    for (int x = fromX; x <= toX; ++x) {
      const int ridge = fromY + (toY - fromY) * (x - fromX) / std::max(1, toX - fromX);
      for (int y = std::max(ridge, snowLine); y < foot; ++y) {
        const int px = rect.x + x;
        const int py = rect.y + y;
        const bool dark = px % 2 != 0 || py % 2 != 0;
        const bool pale = px % 2 == 0 && py % 2 == 0 && px % 4 == py % 4;
        if (inShade(x * 1000 / right, y * 1000 / foot) ? dark : pale) renderer.drawPixel(px, py);
      }
    }
    renderer.drawLine(rect.x + fromX, rect.y + fromY, rect.x + toX, rect.y + toY, 2, true);
  }
  renderer.fillRect(rect.x, rect.y + foot - 1, rect.width, 2);
}
}  // namespace

// Touch readers need no cursor until a button or swipe has moved it.
bool CoverGridHomeUi::showsCursor() const { return cursorUsed || !BoardConfig::hasTouch(); }

// The rows, from the top: the current book, the smaller books, and the menu.
// The list that the smaller books can open comes last in their row.
int CoverGridHomeUi::nextRow(const int from, const int direction) const {
  const int bookCount = static_cast<int>(books->size());
  const int list = bookCount + navCount();
  const bool inMenu = from >= bookCount && from < list;
  const int smallBooks = std::max(0, bookCount - 1);
  const auto across = [](const int column, const int columns, const int target) {
    return std::min((2 * column + 1) * target / (2 * columns), target - 1);
  };
  if (inMenu) {
    if (direction > 0 && bookCount > 0) return 0;
    if (smallBooks > 0) return 1 + across(from - bookCount, navCount(), smallBooks);
    if (rowOpensList) return list;
    return bookCount > 0 ? 0 : from;
  }
  if (bookCount > 0 && from == 0) {
    if (direction < 0) return bookCount;
    if (smallBooks > 0) return 1;
    return rowOpensList ? list : bookCount;
  }
  if (direction < 0 && bookCount > 0) return 0;
  return from == list ? bookCount : bookCount + across(from - 1, smallBooks, navCount());
}

int CoverGridHomeUi::nextInRow(const int from, const int direction) const {
  const int bookCount = static_cast<int>(books->size());
  const int list = bookCount + navCount();
  if (from >= bookCount && from < list) return bookCount + (from - bookCount + navCount() + direction) % navCount();
  // The books, large and small, read as one line, with their list at the end.
  const int count = bookCount + (rowOpensList ? 1 : 0);
  const int next = ((from == list ? bookCount : from) + count + direction) % count;
  return next == bookCount ? list : next;
}

void CoverGridHomeUi::drawBedside(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  const int sideMargin = tallScreen() ? 24 : SIDE_MARGIN;
  const int left = std::max(safe.x, sideMargin);
  const int right = std::min(safe.x + safe.width, renderer.getScreenWidth() - sideMargin);
  const int width = right - left;

  // The menu hangs from the bottom, the book row sits on the hairline, and the
  // current book takes the space that is left.
  const int navHeight = ICON_SIZE + 4 + renderer.getLineHeight(SMALL_FONT_ID);
  // Button hints, where the board has them, need a gap below the menu's cursor.
  const int hintGap = safe.height < UITheme::getContentArea(renderer).height ? 8 : 0;
  const int navTop = safe.y + safe.height - navHeight - hintGap;
  const int hairline = navTop - 14;
  const int rowSlotWidth = (width - (bedsideRowBooks() - 1) * ROW_GAP) / bedsideRowBooks();
  const int rowSlotHeight = slotHeight(rowSlotWidth);
  const int rowTop = hairline - 18 - SHADOW - rowSlotHeight;
  const int top = safe.y + metrics.topPadding + metrics.batteryBarHeight + BoardConfig::ACTIVE.headerOffsetY + 14;
  const int available = rowTop - 24 - top;
  const int currentWidth = std::min(width * (tallScreen() ? 64 : 60) / 100, available * 3 / 4);
  const int currentHeight = slotHeight(currentWidth);
  const int currentTop = top + std::max(0, available - currentHeight) / 2;

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.batteryBarHeight}, nullptr);
  drawBedsideNav(screen, makeRect(left, navTop, width, navHeight));
  const auto row = makeRect(left, rowTop, width, rowSlotHeight);
  if (books->empty()) {
    screen.setContentMarginFromScreen(
        fui::Insets{static_cast<int16_t>(top), static_cast<int16_t>(left),
                    static_cast<int16_t>(renderer.getScreenHeight() - (rowOpensList ? rowTop : hairline)),
                    static_cast<int16_t>(left)});
    drawEmpty(screen);
    if (rowOpensList) drawBedsideRow(screen, row, rowSlotWidth);
    return;
  }
  renderer.fillRect(left + (width - HAIRLINE_WIDTH) / 2, hairline, HAIRLINE_WIDTH, 1);

  noteThumbHeights(currentHeight, rowSlotHeight);
  drawBedsideCurrent(screen, makeRect(left, currentTop, width, currentHeight),
                     makeRect(left, currentTop, currentWidth, currentHeight));

  drawBedsideRow(screen, row, rowSlotWidth);
}

void CoverGridHomeUi::drawBedsideRow(UiScreen& screen, const fui::Rect rect, const int slotWidth) {
  const auto slotAt = [&](const int index) {
    return makeRect(rect.x + index * (slotWidth + ROW_GAP), rect.y, slotWidth, rect.height);
  };
  const int listItem = static_cast<int>(books->size()) + navCount();
  const bool listSelected = rowOpensList && selected == listItem && showsCursor();
  if (rowCaption) {
    const int height = renderer.getLineHeight(SMALL_FONT_ID);
    const int top = rect.y - 6 - height;
    const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, rowCaption);
    int left = rect.x;
    if (rowStartsWithCurrent) {
      // Its own caption; the list's moves along to the next cover.
      const auto caption = renderer.truncatedText(SMALL_FONT_ID, tr(STR_READING_NOW), slotWidth + ROW_GAP - 4);
      renderer.drawText(SMALL_FONT_ID, left, top, caption.c_str());
      left = slotAt(1).x;
    }
    renderer.drawText(SMALL_FONT_ID, left, top, rowCaption);
    if (rowOpensList) {
      // A small chevron: this line opens the list.
      const int x = left + textWidth + 8;
      const int middle = top + height / 2;
      for (int i = 0; i < 5; ++i) {
        renderer.fillRect(x + i, middle - 4 + i, 2, 1);
        renderer.fillRect(x + i, middle + 4 - i, 2, 1);
      }
      screen.frame().hit(makeRect(left - 10, top - 12, textWidth + 60, height + 14), SELECT, listItem, fui::InputTouch);
      if (listSelected) renderer.drawRoundedRect(left - 8, top - 3, textWidth + 30, height + 5, 2, 8, true);
    }
  }
  const int count = std::min<int>(books->size(), maxBooks());
  for (int i = 1; i < count; ++i) {
    const auto slot = slotAt(i - 1);
    screen.frame().hit(grow(slot, ROW_GAP / 2), SELECT, i, fui::InputTouch | fui::InputLongPress);
    drawBedsideCover(slot, i, true);
  }
  if (rowOpensList && count < maxBooks()) {
    const auto slot = slotAt(std::max(0, count - 1));
    screen.frame().hit(grow(slot, ROW_GAP / 2), SELECT, listItem, fui::InputTouch);
    renderer.drawRoundedRect(slot.x, slot.y, slot.width, slot.height, 1, HomeCoverCache::CORNER_RADIUS, true);
    const int x = slot.x + slot.width / 2;
    const int y = slot.y + slot.height / 2;
    renderer.fillRect(x - 10, y - 1, 20, 2);
    renderer.fillRect(x - 1, y - 10, 2, 20);
  }
}

fui::Rect CoverGridHomeUi::drawBedsideCover(fui::Rect slot, const size_t index, const bool centered) {
  // Fit the frame to art narrower than the slot, so no cover gets bars.
  const int artWidth = artWidths[index];
  if (artWidth > 0 && artWidth < slot.width) {
    if (centered) slot.x = static_cast<int16_t>(slot.x + (slot.width - artWidth) / 2);
    slot.width = static_cast<int16_t>(artWidth);
  }
  constexpr int RADIUS = HomeCoverCache::CORNER_RADIUS;
  renderer.fillRoundedRect(slot.x + SHADOW, slot.y + SHADOW, slot.width, slot.height, RADIUS, Color::Black);
  coverCache.paint(slot, index, coverPaths[index], HomeCoverCache::Frame::Rounded);
  // After the paint: a cached cover is restored with up to a byte of margin.
  if (selected == static_cast<int>(index) && (index > 0 || showsCursor())) {
    renderer.drawRoundedRect(slot.x - 6, slot.y - 6, slot.width + 12 + SHADOW, slot.height + 12 + SHADOW, 3, RADIUS + 6,
                             true);
  }
  return slot;
}

void CoverGridHomeUi::drawBedsideCurrent(UiScreen& screen, const fui::Rect area, const fui::Rect slot) {
  screen.frame().hit(area, SELECT, 0, fui::InputTouch | fui::InputLongPress);
  const fui::Rect cover = drawBedsideCover(slot, 0, false);

  const auto& book = books->front();
  const int x = cover.right() + COLUMN_GAP;  // a narrow cover leaves its title more room
  const int width = area.right() - x;

  // The progress mountain stands level with the foot of the cover. Tapping the cover opens the book.
  const bool large = canShow(renderer, UI_20_DIGITS_FONT_ID, progressText);
  const int percentFont = large ? UI_20_DIGITS_FONT_ID : UI_12_FONT_ID;
  const int percentHeight = renderer.getLineHeight(percentFont);
  const int textBottom = progress < 0 ? area.bottom() : area.bottom() - MOUNTAIN_MIN - percentHeight - 8;

  const std::string title = shortTitle(book.title);
  // Lighter than the menus, so the title leads.
  const int authorFont = canShow(renderer, AUTHOR_FONT_ID, book.author.c_str()) ? AUTHOR_FONT_ID : UI_10_FONT_ID;
  const int authorHeight = book.author.empty() ? 0 : renderer.getLineHeight(authorFont);
  constexpr int AUTHOR_LINES = 2;
  // The title faces carry generous line spacing for accents; set them tighter.
  const auto lineHeight = [&](const int font) {
    return renderer.getLineHeight(font) * (font == UI_12_FONT_ID ? 100 : 76) / 100;
  };
  const auto linesFor = [&](const int font) {
    return std::clamp((textBottom - area.y - 12 - AUTHOR_LINES * authorHeight) / std::max(1, lineHeight(font)), 1,
                      TITLE_LINES);
  };
  // The largest title face that shows the whole title without splitting a word.
  int titleFont = UI_12_FONT_ID;
  auto titleStyle = EpdFontFamily::BOLD;
  for (const int font : {TITLE_FONT_ID, TITLE_SMALL_FONT_ID}) {
    if (canShow(renderer, font, title.c_str()) && wordsFit(renderer, font, EpdFontFamily::REGULAR, title, width) &&
        static_cast<int>(renderer.wrappedText(font, title.c_str(), width, TITLE_LINES + 1).size()) <= linesFor(font)) {
      titleFont = font;
      titleStyle = EpdFontFamily::REGULAR;
      break;
    }
  }
  const int titleHeight = lineHeight(titleFont);
  const int titleLines = linesFor(titleFont);
  int y = area.y - 4;
  for (const auto& line : renderer.wrappedText(titleFont, title.c_str(), width, titleLines, titleStyle)) {
    renderer.drawText(titleFont, x, y, line.c_str(), true, titleStyle);
    y += titleHeight;
  }
  if (authorHeight > 0) {
    y += 12;
    for (const auto& line : renderer.wrappedText(authorFont, book.author.c_str(), width, AUTHOR_LINES)) {
      renderer.drawText(authorFont, x, y, line.c_str());
      y += authorHeight;
    }
  }
  if (progress < 0) return;

  // The mountain takes the room the words leave, and the percentage sits at its shoulder.
  const int mountain = std::clamp(area.bottom() - y - percentHeight - 12, MOUNTAIN_MIN, width * 3 / 4);
  const int summit = area.bottom() - mountain;
  drawMountain(renderer, makeRect(x, summit, width, mountain), progress);
  renderer.drawText(percentFont, x, summit - percentHeight, progressText, true,
                    large ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD);
}

void CoverGridHomeUi::drawBedsideNav(UiScreen& screen, const fui::Rect rect) {
  const int count = navCount();
  const std::array<const char*, 6> labels{tr(STR_HOME_FILES), tr(STR_LIBRARY),       tr(STR_JOURNAL),
                                          tr(STR_PLUGINS),    tr(STR_HOME_TRANSFER), tr(STR_SETTINGS_TITLE)};
  for (int i = 0; i < count; ++i) {
    // Equal columns, so the menu items are evenly spaced.
    const int cellLeft = rect.x + rect.width * i / count;
    const int cellWidth = rect.x + rect.width * (i + 1) / count - cellLeft;
    const int value = static_cast<int>(books->size()) + i;
    screen.frame().hit(makeRect(cellLeft, rect.y - 10, cellWidth, rect.height + 20), SELECT, value, fui::InputTouch);
    renderer.drawIcon(navIcon(i), cellLeft + (cellWidth - ICON_SIZE) / 2, rect.y, ICON_SIZE);
    const char* text = labels[slotTab == SlotTab::NONE && i >= 3 ? i + 1 : i];
    const auto label = renderer.truncatedText(SMALL_FONT_ID, text, cellWidth - 4);
    const int labelWidth = renderer.getTextWidth(SMALL_FONT_ID, label.c_str());
    const int labelTop = rect.y + ICON_SIZE + 4;
    renderer.drawText(SMALL_FONT_ID, cellLeft + (cellWidth - labelWidth) / 2, labelTop, label.c_str());
    if (selected == value && showsCursor()) {
      renderer.drawRoundedRect(cellLeft + 6, rect.y - 6, cellWidth - 12, rect.height + 8, 2, 12, true);
    }
  }
}
