#pragma once

#include "components/UiAppHost.h"

// Parts of the two menus that float over a page as a Snug card: the reader's
// swipe-up menu and the swipe-down control panel.
namespace cardPanel {

constexpr int16_t MARGIN = 18;    // from the screen's sides to the card
constexpr int16_t EDGE_GAP = 12;  // from the nearest screen edge to the card or its shadow
constexpr int16_t PAD = 20;       // from the card to what is on it
constexpr int16_t TOOL_CIRCLE = 48;
constexpr int16_t HAIRLINE_BAND = 25;

// True when the active theme draws its menus as cards.
bool enabled();

// Draws the card and makes its inside the screen's content area.
void open(UiAppHost::UiScreen& screen, const freeink::ui::Rect& card);

// One line in the book-title face, or the menu face when the book's can't show it or fit.
int16_t titleHeight(UiAppHost& host);
void title(UiAppHost& host, const freeink::ui::Rect& line, const char* text, freeink::ui::TextAlign align);

// Takes HAIRLINE_BAND from the top of the content area.
void hairline(UiAppHost::UiScreen& screen);

struct Tool {
  freeink::ui::BitmapRef icon;
  const char* label = nullptr;
  freeink::ui::ActionId action = freeink::ui::NO_ACTION;
  int16_t value = 0;
  bool on = false;      // white on a black circle
  bool cursor = false;  // the physical buttons' cursor
  freeink::ui::Rotation rotation = freeink::ui::Rotation::None;
};

// A row of labelled icons; each whole slot is its tap target.
int16_t toolRowHeight(const UiAppHost& host);
void toolRow(UiAppHost::UiScreen& screen, const Tool* tools, int count);

}  // namespace cardPanel
