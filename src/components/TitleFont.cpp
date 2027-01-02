#include "TitleFont.h"

#include <Utf8.h>
#include <strings.h>

#include <algorithm>
#include <cstring>

#include "CrossPointSettings.h"
#include "fontIds.h"

bool titleFont::canShow(const GfxRenderer& renderer, const int fontId, const char* text) {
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

int titleFont::forScreenTitle(const GfxRenderer& renderer, const char* title, const int width) {
  for (const int font : {TITLE_FONT_ID, TITLE_SMALL_FONT_ID}) {
    if (canShow(renderer, font, title) && renderer.getTextWidth(font, title) <= width) return font;
  }
  return 0;
}

bool titleFont::wordsFit(const GfxRenderer& renderer, const int fontId, const EpdFontFamily::Style style,
                         const std::string& text, const int width) {
  size_t start = 0;
  while (start < text.size()) {
    const size_t end = std::min(text.find(' ', start), text.size());
    if (renderer.getTextWidth(fontId, text.substr(start, end - start).c_str(), style) > width) return false;
    start = end + 1;
  }
  return true;
}

std::string titleFont::shortTitle(const std::string& title) {
  constexpr const char* SUFFIX = ": A Novel";
  const size_t length = std::strlen(SUFFIX);
  if (title.size() > length && strcasecmp(title.c_str() + title.size() - length, SUFFIX) == 0) {
    return title.substr(0, title.size() - length);
  }
  return title;
}
