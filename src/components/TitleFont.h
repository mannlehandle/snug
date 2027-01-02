#pragma once

#include <GfxRenderer.h>

#include <string>

// Snug's built-in title and author faces have no fallback fonts.
namespace titleFont {

// False for text the face can't show, and while a custom UI Font is set.
bool canShow(const GfxRenderer& renderer, int fontId, const char* text);

// True when no single word is wider than width.
bool wordsFit(const GfxRenderer& renderer, int fontId, EpdFontFamily::Style style, const std::string& text, int width);

// "Blacktail: A Novel" reads better as "Blacktail".
std::string shortTitle(const std::string& title);

}  // namespace titleFont
