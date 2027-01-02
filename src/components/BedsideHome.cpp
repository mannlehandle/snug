// The Bedside home screen: the current book beside its title, progress and a
// Resume button, a row of four more covers, and a quiet menu below a hairline.
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Utf8.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

#include "CoverGridHomeUi.h"
#include "CrossPointSettings.h"
#include "UITheme.h"
#include "fontIds.h"

namespace fui = freeink::ui;
namespace {
constexpr fui::ActionId SELECT = 1;
constexpr int SIDE_MARGIN = 32;
constexpr int COLUMN_GAP = 26;  // cover to title column
constexpr int ROW_GAP = 20;     // between the small covers
constexpr int SHADOW = 4;
constexpr int ICON_SIZE = 32;
constexpr int HAIRLINE_WIDTH = 72;
constexpr int BUTTON_HEIGHT = 48;
constexpr int BAR_HEIGHT = 10;
constexpr int TITLE_LINES = 5;
// Cover slots are 3:4, the shape of most covers made for e-readers.
constexpr int slotHeight(const int width) { return width * 4 / 3; }

// The Bedside faces are built in only: a custom UI Font, or text they cannot show
// (they have no fallback fonts), takes the regular UI face instead.
bool canShow(const GfxRenderer& renderer, const int fontId, const char* text) {
  if (SETTINGS.uiFontFamilyName[0] != '\0') return false;
  const auto& fonts = renderer.getFontMap();
  const auto font = fonts.find(fontId);
  if (font == fonts.end()) return false;
  auto cursor = reinterpret_cast<const unsigned char*>(text);
  while (const uint32_t cp = utf8NextCodepoint(&cursor)) {
    if (!font->second.hasCodepoint(cp)) return false;
  }
  return true;
}

bool wordsFit(const GfxRenderer& renderer, const int fontId, const EpdFontFamily::Style style, const std::string& text,
              const int width) {
  size_t start = 0;
  while (start < text.size()) {
    const size_t end = std::min(text.find(' ', start), text.size());
    if (renderer.getTextWidth(fontId, text.substr(start, end - start).c_str(), style) > width) return false;
    start = end + 1;
  }
  return true;
}

// "Blacktail: A Novel" reads better as "Blacktail" in a narrow column.
std::string shortTitle(const std::string& title) {
  constexpr const char* SUFFIX = ": A Novel";
  const size_t length = std::strlen(SUFFIX);
  if (title.size() > length && strcasecmp(title.c_str() + title.size() - length, SUFFIX) == 0) {
    return title.substr(0, title.size() - length);
  }
  return title;
}

// The menu icons with their strokes thinned by a pixel. Ink is a 0 bit.
void drawLightIcon(const GfxRenderer& renderer, const uint8_t* icon, const int x, const int y) {
  constexpr int STRIDE = ICON_SIZE / 8;
  std::array<uint8_t, STRIDE * ICON_SIZE> light;
  light.fill(0xFF);
  const auto ink = [icon](const int col, const int row) {
    return col >= 0 && row >= 0 && (icon[row * STRIDE + col / 8] & (0x80 >> (col % 8))) == 0;
  };
  for (int row = 0; row < ICON_SIZE; ++row) {
    for (int col = 0; col < ICON_SIZE; ++col) {
      if (ink(col, row) && (ink(col - 1, row) || ink(col, row - 1))) {
        light[row * STRIDE + col / 8] &= static_cast<uint8_t>(~(0x80 >> (col % 8)));
      }
    }
  }
  renderer.drawIcon(light.data(), x, y, ICON_SIZE);
}

fui::Rect grow(const fui::Rect rect, const int by) {
  return fui::Rect{static_cast<int16_t>(rect.x - by), static_cast<int16_t>(rect.y - by),
                   static_cast<int16_t>(rect.width + 2 * by), static_cast<int16_t>(rect.height + 2 * by)};
}

fui::Rect makeRect(const int x, const int y, const int width, const int height) {
  return fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width),
                   static_cast<int16_t>(height)};
}
}  // namespace

// Touch readers need no cursor until a button or swipe has moved it.
bool CoverGridHomeUi::showsCursor() const { return cursorUsed || !BoardConfig::hasTouch(); }

void CoverGridHomeUi::drawBedside(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true);
  const int left = std::max(safe.x, SIDE_MARGIN);
  const int right = std::min(safe.x + safe.width, renderer.getScreenWidth() - SIDE_MARGIN);
  const int width = right - left;

  // The menu hangs from the bottom, the book row sits on the hairline, and the
  // current book takes the space that is left.
  const int navHeight = ICON_SIZE + 4 + renderer.getLineHeight(SMALL_FONT_ID);
  // Button hints, where the board has them, need a gap below the menu's cursor.
  const int hintGap = safe.height < UITheme::getContentArea(renderer).height ? 8 : 0;
  const int navTop = safe.y + safe.height - navHeight - hintGap;
  const int hairline = navTop - 14;
  const int rowSlotWidth = (width - (BEDSIDE_ROW_BOOKS - 1) * ROW_GAP) / BEDSIDE_ROW_BOOKS;
  const int rowSlotHeight = slotHeight(rowSlotWidth);
  const int rowTop = hairline - 18 - SHADOW - rowSlotHeight;
  const int top = safe.y + metrics.topPadding + metrics.batteryBarHeight + BoardConfig::ACTIVE.headerOffsetY + 14;
  const int available = rowTop - 24 - top;
  const int currentWidth = std::min(width * 3 / 5, available * 3 / 4);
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
    screen.frame().hit(grow(slot, ROW_GAP / 2), SELECT, i, fui::InputTouch);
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
  if (index > 0 && selected == static_cast<int>(index)) {
    renderer.drawRoundedRect(slot.x - 6, slot.y - 6, slot.width + 12 + SHADOW, slot.height + 12 + SHADOW, 3, RADIUS + 6,
                             true);
  }
  return slot;
}

void CoverGridHomeUi::drawBedsideCurrent(UiScreen& screen, const fui::Rect area, const fui::Rect slot) {
  screen.frame().hit(area, SELECT, 0, fui::InputTouch);
  const fui::Rect cover = drawBedsideCover(slot, 0, false);

  const auto& book = books->front();
  const int x = cover.right() + COLUMN_GAP;  // a narrow cover leaves its title more room
  const int width = area.right() - x;
  const int buttonTop = area.bottom() - BUTTON_HEIGHT;

  // Resume button, the lowest item, level with the foot of the cover.
  renderer.fillRoundedRect(x, buttonTop, width, BUTTON_HEIGHT, BUTTON_HEIGHT / 2, Color::Black);
  const char* action = hasContinueReading ? tr(STR_RESUME) : tr(STR_OPEN);
  const auto label = renderer.truncatedText(UI_10_FONT_ID, action, width - BUTTON_HEIGHT / 2, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID,
                    x + (width - renderer.getTextWidth(UI_10_FONT_ID, label.c_str(), EpdFontFamily::BOLD)) / 2,
                    buttonTop + (BUTTON_HEIGHT - renderer.getLineHeight(UI_10_FONT_ID)) / 2, label.c_str(), false,
                    EpdFontFamily::BOLD);
  if (selected == 0 && showsCursor()) {
    renderer.drawRoundedRect(x - 5, buttonTop - 5, width + 10, BUTTON_HEIGHT + 10, 2, BUTTON_HEIGHT / 2 + 5, true);
  }

  int textBottom = buttonTop - 20;
  if (progress >= 0) {
    const int barTop = textBottom - BAR_HEIGHT;
    renderer.drawRoundedRect(x, barTop + 2, width, BAR_HEIGHT - 4, 1, (BAR_HEIGHT - 4) / 2, true);
    const int filled = width * std::min(progress, 100) / 100;
    if (filled > 0) {
      renderer.fillRoundedRect(x, barTop, std::max(filled, BAR_HEIGHT), BAR_HEIGHT, BAR_HEIGHT / 2, Color::Black);
    }
    const bool large = canShow(renderer, UI_20_DIGITS_FONT_ID, progressText);
    const int font = large ? UI_20_DIGITS_FONT_ID : UI_12_FONT_ID;
    const int percentTop = barTop - 4 - renderer.getLineHeight(font);
    renderer.drawText(font, x, percentTop, progressText, true, large ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD);
    textBottom = percentTop - 8;
  }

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
  if (authorHeight == 0) return;
  y += 12;
  for (const auto& line : renderer.wrappedText(authorFont, book.author.c_str(), width, AUTHOR_LINES)) {
    renderer.drawText(authorFont, x, y, line.c_str());
    y += authorHeight;
  }
}

void CoverGridHomeUi::drawBedsideNav(UiScreen& screen, const fui::Rect rect) {
  const int count = navCount();
  const std::array<const char*, 5> labels{tr(STR_HOME_FILES), tr(STR_LIBRARY),
                                          slotTab == SlotTab::OPDS ? "OPDS" : tr(STR_PLUGINS), tr(STR_HOME_TRANSFER),
                                          tr(STR_SETTINGS_TITLE)};
  for (int i = 0; i < count; ++i) {
    // Equal columns, so four items sit centered under the four covers.
    const int cellLeft = rect.x + rect.width * i / count;
    const int cellWidth = rect.x + rect.width * (i + 1) / count - cellLeft;
    const int value = static_cast<int>(books->size()) + i;
    screen.frame().hit(makeRect(cellLeft, rect.y - 10, cellWidth, rect.height + 20), SELECT, value, fui::InputTouch);
    drawLightIcon(renderer, navIcon(i), cellLeft + (cellWidth - ICON_SIZE) / 2, rect.y);
    const char* text = labels[slotTab == SlotTab::NONE && i >= 2 ? i + 1 : i];
    const auto label = renderer.truncatedText(SMALL_FONT_ID, text, cellWidth - 4);
    const int labelWidth = renderer.getTextWidth(SMALL_FONT_ID, label.c_str());
    const int labelTop = rect.y + ICON_SIZE + 4;
    renderer.drawText(SMALL_FONT_ID, cellLeft + (cellWidth - labelWidth) / 2, labelTop, label.c_str());
    if (selected == value && showsCursor()) {
      renderer.drawRoundedRect(cellLeft + 6, rect.y - 6, cellWidth - 12, rect.height + 8, 2, 12, true);
    }
  }
}
