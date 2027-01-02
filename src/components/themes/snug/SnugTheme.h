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
  m.buttonHintsHeight = 26;
  m.headerUnderlineSize = 0;
  m.headerTitleAlign = 1;  // center
  m.popupFrameThickness = CARD_BORDER;
  m.popupCornerRadius = CARD_RADIUS;
  // Black text and progress on a white card.
  m.popupTextInverted = true;
  m.popupProgressFillInverted = true;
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
  // Plain labels with a tick toward the button, in place of Lyra's boxes.
  void drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                       const char* btn4) const override;
  void drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn, const char* bottomBtn) const override;
  Rect drawPopup(const GfxRenderer& renderer, const char* message) const override;

 protected:
  void drawSelectedTile(const GfxRenderer& renderer, Rect tile) const override;
};
