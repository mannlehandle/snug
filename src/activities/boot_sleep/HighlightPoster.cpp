#include "HighlightPoster.h"

#include <VectorFontSupport.h>

#if CROSSPOINT_VECTOR_FONTS

#include <FtFont.h>
#include <Utf8.h>
#include <builtinFonts/aside_ttf.h>
#include <builtinFonts/headline_ttf.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "components/TitleFont.h"
#include "fontIds.h"
#include "util/HeadlineWords.h"

namespace {
// Outlines scale evenly, so text is measured once at this size and scaled.
constexpr int MEASURED_AT = 200;

class Face {
 public:
  Face(const uint8_t* data, const uint32_t length) {
    freeink::font::FtFont::RenderOptions options;
    options.hinting = freeink::font::FtFont::HintingMode::None;
    ready = font.init(data, length, MEASURED_AT) && font.setRenderOptions(options);
  }

  bool isReady() const { return ready; }

  // The width at MEASURED_AT, or -1 when the face lacks a letter.
  int measure(const std::string& text) {
    int pen = 0;
    const bool complete = eachLetter(text, MEASURED_AT, [&](const uint32_t cp, const int kerning) {
      freeink::font::FtFont::GlyphMetrics metrics;
      if (!font.hasGlyph(cp) || !font.metrics26_6(cp, MEASURED_AT * 64, metrics)) return false;
      pen += kerning + metrics.advance26_6;
      return true;
    });
    return complete ? (pen + 63) / 64 : -1;
  }

  void draw(const GfxRenderer& renderer, const std::string& text, const int left, const int baseline, const int size) {
    // At small sizes the hairlines are thinner than a pixel and would drop out.
    const int inkFrom = size < 48 ? 56 : 112;
    int pen = left * 64;
    eachLetter(text, size, [&](const uint32_t cp, const int kerning) {
      freeink::font::FtFont::GlyphMetrics metrics;
      if (!font.metrics26_6(cp, size * 64, metrics)) return true;
      pen += kerning;
      if (const auto* glyph = font.rasterize26_6(cp, size * 64)) {
        const int x = (pen + 32) / 64 + glyph->xoff;
        for (int row = 0; row < glyph->height; ++row) {
          for (int column = 0; column < glyph->width; ++column) {
            if (glyph->pixels[row * glyph->width + column] >= inkFrom) {
              renderer.drawPixel(x + column, baseline + glyph->yoff + row);
            }
          }
        }
      }
      pen += metrics.advance26_6;
      return true;
    });
  }

 private:
  template <typename Each>
  bool eachLetter(const std::string& text, const int size, const Each& each) {
    auto cursor = reinterpret_cast<const unsigned char*>(text.c_str());
    uint32_t previous = 0;
    while (const uint32_t cp = utf8NextCodepoint(&cursor)) {
      if (!each(cp, previous != 0 ? font.kerning26_6(previous, cp, size * 64) : 0)) return false;
      previous = cp;
    }
    return true;
  }

  freeink::font::FtFont font;
  bool ready = false;
};

struct Line {
  size_t first;
  size_t end;
  int size;  // of the capitals
};

// The fewest lines that hold the widths, each as even as the others can be.
// Empty when one is wider than the line.
std::vector<Line> breakLines(const std::vector<int>& widths, const int space, const int width) {
  const size_t count = widths.size();
  if (std::any_of(widths.begin(), widths.end(), [&](const int one) { return one > width; })) return {};
  // best[end] is the smallest sum of squared gaps for the first `end` words in the current number of lines.
  constexpr uint32_t NEVER = UINT32_MAX;
  std::vector<uint32_t> best(count + 1, NEVER);
  best[0] = 0;
  std::vector<std::vector<uint16_t>> starts;
  while (best[count] == NEVER) {
    std::vector<uint32_t> next(count + 1, NEVER);
    std::vector<uint16_t> from(count + 1, 0);
    for (size_t end = 1; end <= count; ++end) {
      int lineWidth = -space;
      for (size_t start = end; start-- > 0;) {
        lineWidth += space + widths[start];
        if (lineWidth > width) break;
        if (best[start] == NEVER) continue;
        const uint32_t gap = width - lineWidth;
        // A word alone on a short line looks lost.
        const uint32_t lonely = end - start == 1 && count > 1 ? gap * gap * 3 : 0;
        const uint32_t sum = best[start] + gap * gap + lonely;
        if (sum < next[end]) {
          next[end] = sum;
          from[end] = static_cast<uint16_t>(start);
        }
      }
    }
    best = std::move(next);
    starts.push_back(std::move(from));
  }
  std::vector<Line> lines(starts.size());
  size_t end = count;
  for (size_t line = lines.size(); line-- > 0;) {
    lines[line] = {starts[line][end], end, 0};
    end = lines[line].first;
  }
  return lines;
}

class Poster {
 public:
  Poster(const GfxRenderer& renderer, const std::string& passage)
      : renderer(renderer),
        capitals(headline_ttf, sizeof(headline_ttf)),
        italics(aside_ttf, sizeof(aside_ttf)),
        words(headlineWords(passage)),
        width(renderer.getScreenWidth() * 6 / 7) {}

  bool draw(const std::string& title, const std::string& author) {
    if (!capitals.isReady() || !italics.isReady() || words.empty()) return false;
    for (const auto& word : words) {
      const int wide = face(word.little).measure(word.text);
      if (wide < 0) return false;
      widths.push_back(wide);
    }

    const int screenHeight = renderer.getScreenHeight();
    const int titleWidth = italics.measure(title);
    if (titleWidth < 0) return false;
    const int bookSize = std::min(width / 15, width * MEASURED_AT / std::max(1, titleWidth));
    if (bookSize < width / 26) return false;
    const int authorFont =
        titleFont::canShow(renderer, AUTHOR_FONT_ID, author.c_str()) ? AUTHOR_FONT_ID : UI_10_FONT_ID;
    const std::string by = renderer.truncatedText(authorFont, author.c_str(), width);
    const int authorHeight = by.empty() ? 0 : renderer.getLineHeight(authorFont);
    const int titleAt = titleWidth * bookSize / MEASURED_AT;
    const int authorAt = by.empty() ? 0 : renderer.getTextAdvanceX(authorFont, by.c_str(), EpdFontFamily::REGULAR);
    const bool side = !by.empty() && !title.empty() && authorAt + titleAt + bookSize <= width;
    constexpr int RULE_GAP = 32;
    constexpr int CREDIT_GAP = 12;
    const int credit = RULE_GAP + 2 + CREDIT_GAP + std::max(authorHeight, bookSize * 5 / 4) * (side ? 1 : 2);

    const int room = screenHeight * 7 / 8 - credit;
    if (!layOut(room)) return false;

    renderer.clearScreen();
    int y = (screenHeight - height - credit) / 2;
    for (const Line& line : lines) {
      y += heightOf(line.size);
      int x = (renderer.getScreenWidth() - lineWidth(line) * line.size / MEASURED_AT) / 2;
      for (size_t i = line.first; i < line.end; ++i) {
        const bool little = words[i].little;
        face(little).draw(renderer, words[i].text, x, y, line.size);
        x += (widths[i] + spaceAfter(i)) * line.size / MEASURED_AT;
      }
      y += gapBelow(line.size);
    }
    // The author on the left and the book on the right, or one above the other when they are long.
    const int screenWidth = renderer.getScreenWidth();
    const int margin = (screenWidth - width) / 2;
    y = (screenHeight + height - credit) / 2 + RULE_GAP;
    renderer.fillRect(margin, y, width, 2);
    y += 2 + CREDIT_GAP;
    if (!by.empty()) renderer.drawText(authorFont, side ? margin : (screenWidth - authorAt) / 2, y, by.c_str());
    const int baseline = y + renderer.getFontAscenderSize(authorFont) + (side || by.empty() ? 0 : authorHeight);
    italics.draw(renderer, title, side ? screenWidth - margin - titleAt : (screenWidth - titleAt) / 2, baseline,
                 bookSize);
    return true;
  }

 private:
  Face& face(const bool little) { return little ? italics : capitals; }

  // Capitals are seven tenths of the size. The gap leaves room for the tails of the italics.
  static int heightOf(const int size) { return size * 7 / 10; }
  static int gapBelow(const int size) { return size * 3 / 10 + 2; }

  int spaceAfter(const size_t word) const { return words[word].text.ends_with("\xE2\x80\x94") ? 0 : SPACE; }

  // As measured.
  int lineWidth(const Line& line) const {
    int total = 0;
    for (size_t i = line.first; i < line.end; ++i) total += widths[i] + (i + 1 < line.end ? spaceAfter(i) : 0);
    return total;
  }

  // A few words to a line, and every line as wide as it can be, as large as the room allows.
  bool layOut(const int room) {
    for (int size = width / 6; size >= width / 15; size -= 2) {
      lines = breakLines(widths, SPACE, width * MEASURED_AT / size);
      if (lines.empty()) continue;
      // Only a short highlight, with a few words on every line even so, goes this large.
      if (size > width / 8 &&
          std::any_of(lines.begin(), lines.end(), [](const Line& line) { return line.end - line.first == 1; })) {
        continue;
      }
      const int largest = std::min(width / 4, size * 2);
      height = 0;
      for (Line& line : lines) {
        line.size = std::min(largest, width * MEASURED_AT / std::max(1, lineWidth(line)));
        height += heightOf(line.size) + gapBelow(line.size);
      }
      height -= gapBelow(lines.back().size);
      if (height <= room) return true;
    }
    return false;
  }

  static constexpr int SPACE = MEASURED_AT / 4;

  const GfxRenderer& renderer;
  Face capitals;
  Face italics;
  std::vector<HeadlineWord> words;
  std::vector<int> widths;  // of each word, as measured
  const int width;
  std::vector<Line> lines;
  int height = 0;
};
}  // namespace

bool drawHighlightPoster(const GfxRenderer& renderer, const std::string& passage, const std::string& title,
                         const std::string& author) {
  return Poster(renderer, passage).draw(title, author);
}

#else

bool drawHighlightPoster(const GfxRenderer&, const std::string&, const std::string&, const std::string&) {
  return false;
}

#endif
