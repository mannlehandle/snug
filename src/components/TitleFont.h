#pragma once

#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>

#include <string>

// Snug's built-in title and author faces have no fallback fonts.
namespace titleFont {

// The FreeInkUI font slots that hold the two title sizes on every app screen.
constexpr freeink::ui::FontId SLOT = freeink::ui::GfxRendererTarget::FONT_NOTOSANS_18;
constexpr freeink::ui::FontId SMALL_SLOT = freeink::ui::GfxRendererTarget::FONT_NOTOSANS_16;

// The largest title size that shows all of a screen's title in this width, or 0.
int forScreenTitle(const GfxRenderer& renderer, const char* title, int width);

// False for text the face can't show, and while a custom UI Font is set.
bool canShow(const GfxRenderer& renderer, int fontId, const char* text);

// True when no single word is wider than width.
bool wordsFit(const GfxRenderer& renderer, int fontId, EpdFontFamily::Style style, const std::string& text, int width);

// "Blacktail: A Novel" reads better as "Blacktail".
std::string shortTitle(const std::string& title);

}  // namespace titleFont
