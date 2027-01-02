#include "CardPanel.h"

#include <GfxRenderer.h>

#include <algorithm>

#include "components/TitleFont.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace cardPanel {
namespace {
// A font slot no menu uses for anything else.
constexpr fui::FontId TITLE_SLOT = fui::GfxRendererTarget::FONT_NOTOSANS_18;
constexpr int16_t ICON = 32;
constexpr int16_t LABEL_GAP = 4;
const fui::Paint INK = fui::Paint::solid(fui::Color::Black);
}  // namespace

bool enabled() { return UITheme::getInstance().getMetrics().cards; }

void open(UiAppHost::UiScreen& screen, const fui::Rect& card) {
  CardTarget::card(screen.target(), card);
  const fui::Rect safe = screen.frame().safeRect();
  screen.setContentMargin(fui::Insets{
      static_cast<int16_t>(card.y + PAD - safe.y), static_cast<int16_t>(safe.right() - card.right() + PAD),
      static_cast<int16_t>(safe.bottom() - card.bottom() + PAD), static_cast<int16_t>(card.x + PAD - safe.x)});
}

int16_t titleHeight(UiAppHost& host) {
  const int16_t menu = host.uiTarget.lineHeight(fui::GfxRendererTarget::FONT_BODY);
  if (!titleFont::canShow(host.uiRenderer, TITLE_SMALL_FONT_ID, "A")) return menu;
  host.uiTarget.setFont(TITLE_SLOT, TITLE_SMALL_FONT_ID);
  return std::max(menu, host.uiTarget.lineHeight(TITLE_SLOT));
}

void title(UiAppHost& host, const fui::Rect& line, const char* text, const fui::TextAlign align) {
  if (!text) return;
  fui::TextStyle style;
  style.font = fui::GfxRendererTarget::FONT_BODY;
  style.bold = true;
  style.align = align;
  if (titleFont::canShow(host.uiRenderer, TITLE_SMALL_FONT_ID, text) &&
      host.uiRenderer.getTextWidth(TITLE_SMALL_FONT_ID, text) <= line.width) {
    host.uiTarget.setFont(TITLE_SLOT, TITLE_SMALL_FONT_ID);
    style.font = TITLE_SLOT;
    style.bold = false;
  }
  host.uiTarget.text(line, text, style);
}

void hairline(UiAppHost::UiScreen& screen) {
  const fui::Rect band = screen.takeTop(HAIRLINE_BAND);
  screen.target().fill(fui::Rect{static_cast<int16_t>(band.x + (band.width - SnugMetrics::HAIRLINE_WIDTH) / 2),
                                 static_cast<int16_t>(band.y + band.height / 2), SnugMetrics::HAIRLINE_WIDTH, 1},
                       INK);
}

int16_t toolRowHeight(const UiAppHost& host) {
  return static_cast<int16_t>(TOOL_CIRCLE + LABEL_GAP + host.uiTarget.lineHeight(fui::GfxRendererTarget::FONT_SMALL));
}

void toolRow(UiAppHost::UiScreen& screen, const Tool* tools, const int count) {
  const int16_t labelHeight = screen.target().lineHeight(fui::GfxRendererTarget::FONT_SMALL);
  const fui::Rect row = screen.takeTop(static_cast<int16_t>(TOOL_CIRCLE + LABEL_GAP + labelHeight));
  fui::TextStyle style = screen.theme().smallText;
  style.align = fui::TextAlign::Center;
  style.bold = true;
  // Each slot is as wide as its label needs, and the spare room is shared.
  const auto needed = [&](const Tool& tool) {
    return std::max(TOOL_CIRCLE, screen.target().measureText(style.font, tool.label, style).width);
  };
  int total = 0;
  for (int i = 0; i < count; ++i) total += needed(tools[i]);
  int before = 0;
  for (int i = 0; i < count; ++i) {
    const Tool& tool = tools[i];
    const int spare = row.width - total;
    const int16_t left = static_cast<int16_t>(row.x + before + spare * i / count);
    before += needed(tool);
    const fui::Rect slot{left, row.y, static_cast<int16_t>(row.x + before + spare * (i + 1) / count - left),
                         row.height};
    const fui::Rect circle{static_cast<int16_t>(slot.x + (slot.width - TOOL_CIRCLE) / 2), slot.y, TOOL_CIRCLE,
                           TOOL_CIRCLE};
    if (tool.on) screen.target().fill(circle, INK, TOOL_CIRCLE / 2);
    if (tool.cursor) screen.target().stroke(slot.inset(fui::Insets{-4, 1, -6, 1}), INK, 2, SnugMetrics::CARD_RADIUS);
    constexpr int16_t INSET = (TOOL_CIRCLE - ICON) / 2;
    screen.target().bitmap(circle.inset(fui::Insets{INSET, INSET, INSET, INSET}), tool.icon, fui::BitmapMode::Center,
                           fui::Paint::solid(tool.on ? fui::Color::White : fui::Color::Black), tool.rotation);
    screen.target().text(fui::Rect{slot.x, static_cast<int16_t>(slot.bottom() - labelHeight), slot.width, labelHeight},
                         tool.label, style);
    if (tool.action != fui::NO_ACTION) screen.frame().hit(slot, tool.action, tool.value, fui::InputTouch);
  }
}

}  // namespace cardPanel
