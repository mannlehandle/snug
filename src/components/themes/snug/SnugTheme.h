#pragma once

#include "components/themes/lyra/LyraTheme.h"

// Snugstyle: menus as the cards on the Bedside home screen. Whatever is
// selected or floating is a white card with a book's solid shadow, and a page
// title sits centered over a short hairline.
namespace SnugMetrics {
constexpr int CARD_BORDER = 3;  // with CARD_RADIUS, what CardTarget gives a shadow
constexpr int CARD_RADIUS = 12;
constexpr int CARD_SHADOW = 5;
constexpr int HAIRLINE_WIDTH = 72;

constexpr ThemeMetrics makeValues() {
  ThemeMetrics m = LyraMetrics::values;
  m.cards = true;
  m.listRowHeight = 44;
  m.listRowGap = 8;
  m.listRowRadius = CARD_RADIUS;
  m.listInset = 22;
  m.listSidePadding = 16;
  m.listSelectionStyle = 0;  // the row styles in uiThemeTokens() draw the card
  m.headerUnderlineSize = 0;
  m.headerTitleAlign = 1;  // center
  m.popupFrameThickness = CARD_BORDER;
  m.popupCornerRadius = CARD_RADIUS;
  m.controlRadius = 28;
  m.sheetRadius = CARD_RADIUS;
  m.capsuleRadius = 28;
  return m;
}
constexpr ThemeMetrics values = makeValues();
}  // namespace SnugMetrics

class SnugTheme : public LyraTheme {
 public:
  void drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle = nullptr,
                  bool backButton = true) const override;
};
