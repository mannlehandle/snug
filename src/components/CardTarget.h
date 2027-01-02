#pragma once
#include <FreeInkUIGfxRenderer.h>

#include "components/themes/snug/SnugTheme.h"

// Draws through to the renderer's target, and adds a book's solid shadow to
// every outline with the Snug card's border and radius. FreeInkUI styles have
// no shadow of their own. A component strokes its box before its contents, so
// the card can be laid down again on top of the shadow.
class CardTarget final : public freeink::ui::DrawTarget {
  using Rect = freeink::ui::Rect;
  using Paint = freeink::ui::Paint;
  freeink::ui::GfxRendererTarget& target;

 public:
  explicit CardTarget(freeink::ui::GfxRendererTarget& target) : target(target) {}

  static void card(DrawTarget& to, const Rect rect) {
    namespace fui = freeink::ui;
    constexpr int16_t SHADOW = SnugMetrics::CARD_SHADOW;
    constexpr uint8_t RADIUS = SnugMetrics::CARD_RADIUS;
    to.fill(Rect{static_cast<int16_t>(rect.x + SHADOW), static_cast<int16_t>(rect.y + SHADOW), rect.width, rect.height},
            Paint::solid(fui::Color::Black), RADIUS);
    to.fill(rect, Paint::solid(fui::Color::White), RADIUS);
    to.stroke(rect, Paint::solid(fui::Color::Black), SnugMetrics::CARD_BORDER, RADIUS);
  }

  Rect clipRect() const override { return target.clipRect(); }
  bool setClipRect(const Rect rect) override { return target.setClipRect(rect); }
  freeink::ui::Size measureText(const freeink::ui::FontId font, const char* text,
                                const freeink::ui::TextStyle style) const override {
    return target.measureText(font, text, style);
  }
  int16_t lineHeight(const freeink::ui::FontId font) const override { return target.lineHeight(font); }
  Rect inkBounds(const freeink::ui::FontId font, const char* text, const freeink::ui::TextStyle style) const override {
    return target.inkBounds(font, text, style);
  }
  void fill(const Rect rect, const Paint paint, const uint8_t radius, const uint8_t corners) override {
    target.fill(rect, paint, radius, corners);
  }
  void stroke(const Rect rect, const Paint paint, const uint8_t width, const uint8_t radius,
              const uint8_t corners) override {
    if (width == SnugMetrics::CARD_BORDER && radius == SnugMetrics::CARD_RADIUS && corners == freeink::ui::CornersAll) {
      card(target, rect);
    } else {
      target.stroke(rect, paint, width, radius, corners);
    }
  }
  void line(const freeink::ui::Point from, const freeink::ui::Point to, const uint8_t width,
            const Paint paint) override {
    target.line(from, to, width, paint);
  }
  void triangle(const freeink::ui::Point a, const freeink::ui::Point b, const freeink::ui::Point c,
                const Paint paint) override {
    target.triangle(a, b, c, paint);
  }
  void text(const Rect rect, const char* text, const freeink::ui::TextStyle style) override {
    target.text(rect, text, style);
  }
  void bitmap(const Rect rect, const freeink::ui::BitmapRef bitmap, const freeink::ui::BitmapMode mode,
              const Paint foreground, const freeink::ui::Rotation rotation) override {
    target.bitmap(rect, bitmap, mode, foreground, rotation);
  }
};
