#include "SnugTheme.h"

#include <GfxRenderer.h>
#include <HalGPIO.h>

#include <algorithm>
#include <cmath>

#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int TICK = 3;
constexpr int TICK_LENGTH = 22;
}  // namespace

void SnugTheme::drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title, const char* subtitle,
                           const bool backButton) const {
  LyraTheme::drawHeader(renderer, rect, title, subtitle, backButton);
  if (!title || rect.height < SnugMetrics::values.headerHeight) return;
  renderer.fillRect(rect.x + (rect.width - SnugMetrics::HAIRLINE_WIDTH) / 2, rect.y + rect.height - 2,
                    SnugMetrics::HAIRLINE_WIDTH, 1);
}

void SnugTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                const char* btn4) const {
  if (buttonHintsHidden()) return;
  const auto orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  constexpr int WIDTH = 92;
  constexpr int HEIGHT = SnugMetrics::values.buttonHintsHeight;
  const int top = renderer.getScreenHeight() - HEIGHT;
  // A gray pass only has to take the page's grays out from under the labels.
  const bool grayPass = renderer.getRenderMode() != GfxRenderer::BW && !renderer.grayPlanesAreAbsolute();
  const char* labels[] = {btn1, btn2, btn3, btn4};
  for (int i = 0; i < 4; ++i) {
    if (!labels[i] || !labels[i][0]) continue;
    const int x = frontHintX(renderer, i);
    renderer.fillRect(x, top, WIDTH, HEIGHT, grayPass);
    if (grayPass) continue;
    const std::string label = renderer.truncatedText(SMALL_FONT_ID, labels[i], WIDTH);
    renderer.drawText(SMALL_FONT_ID, x + (WIDTH - renderer.getTextWidth(SMALL_FONT_ID, label.c_str())) / 2, top + 2,
                      label.c_str());
    renderer.fillRect(x + (WIDTH - TICK_LENGTH) / 2, top + HEIGHT - TICK, TICK_LENGTH, TICK);
  }
  renderer.setOrientation(orientation);
}

void SnugTheme::drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn, const char* bottomBtn) const {
  if (buttonHintsHidden()) return;
  constexpr int LENGTH = 78;
  constexpr int WIDTH = SnugMetrics::values.sideButtonHintsWidth;
  const bool bothEdges = gpio.hasEdgeSideButtons();
  const char* labels[] = {topBtn, bottomBtn};
  for (int i = 0; i < 2; ++i) {
    if (!labels[i] || !labels[i][0]) continue;
    const bool left = bothEdges && i == 0;
    const int edge = left ? 0 : renderer.getScreenWidth();
    const int y = bothEdges ? 155 : 345 + i * (LENGTH + 5);
    renderer.fillRect(left ? 0 : edge - WIDTH, y, WIDTH, LENGTH, false);
    const std::string label = renderer.truncatedText(SMALL_FONT_ID, labels[i], LENGTH);
    const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, label.c_str());
    renderer.drawTextRotated90CW(SMALL_FONT_ID, left ? TICK + 2 : edge - WIDTH + 2, y + (LENGTH + textWidth) / 2,
                                 label.c_str());
    renderer.fillRect(left ? 0 : edge - TICK, y + (LENGTH - TICK_LENGTH) / 2, TICK, TICK_LENGTH);
  }
}

// The tile's contents are already drawn, so only its outline and the part of
// its shadow that shows are added, a row at a time.
void SnugTheme::drawSelectedTile(const GfxRenderer& renderer, const Rect tile) const {
  constexpr int RADIUS = SnugMetrics::CARD_RADIUS;
  constexpr int SHADOW = SnugMetrics::CARD_SHADOW;
  // How far a card's rounded corners hold it back from its sides, `row` pixels down.
  const auto corner = [&tile](const int row) {
    const int fromEnd = std::min(row, tile.height - 1 - row);
    if (fromEnd >= RADIUS) return 0;
    const float rise = RADIUS - fromEnd - 0.5f;
    return RADIUS - static_cast<int>(std::sqrt(RADIUS * RADIUS - rise * rise));
  };
  for (int row = SHADOW; row < tile.height + SHADOW; ++row) {
    const int y = tile.y + row;
    const int shadowCorner = corner(row - SHADOW);
    const int left = tile.x + SHADOW + shadowCorner;
    const int right = tile.x + tile.width + SHADOW - shadowCorner;
    if (row >= tile.height) {
      renderer.fillRect(left, y, right - left, 1);
      continue;
    }
    const int cardLeft = tile.x + corner(row);
    const int cardRight = tile.x + tile.width - corner(row);
    if (cardLeft > left) renderer.fillRect(left, y, cardLeft - left, 1);
    if (right > cardRight) renderer.fillRect(cardRight, y, right - cardRight, 1);
  }
  renderer.drawRoundedRect(tile.x, tile.y, tile.width, tile.height, SnugMetrics::CARD_BORDER, RADIUS, true);
}

Rect SnugTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  const auto& m = SnugMetrics::values;
  constexpr int RADIUS = SnugMetrics::CARD_RADIUS;
  constexpr int BORDER = SnugMetrics::CARD_BORDER;
  constexpr int SHADOW = SnugMetrics::CARD_SHADOW;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message);
  const int w = textWidth + m.popupMarginX * 2;
  const int h = renderer.getLineHeight(UI_12_FONT_ID) + m.popupMarginY * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;
  const int y = static_cast<int>(renderer.getScreenHeight() * m.popupTopOffsetRatio);
  renderer.fillRoundedRect(x + SHADOW, y + SHADOW, w, h, RADIUS, Color::Black);
  renderer.fillRoundedRect(x, y, w, h, RADIUS, Color::White);
  renderer.drawRoundedRect(x, y, w, h, BORDER, RADIUS, true);
  renderer.drawText(UI_12_FONT_ID, x + m.popupMarginX, y + m.popupMarginY + m.popupTextBaselineOffsetY, message);
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}
