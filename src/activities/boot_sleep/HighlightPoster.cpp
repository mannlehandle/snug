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

struct Extent {
  int width = 0;
  int above = 0;  // ink above the baseline
  int below = 0;  // ink below it

  Extent at(const int size) const {
    return {width * size / MEASURED_AT, above * size / MEASURED_AT, below * size / MEASURED_AT};
  }
};

class Face {
 public:
  Face(const uint8_t* data, const uint32_t length) {
    freeink::font::FtFont::RenderOptions options;
    options.hinting = freeink::font::FtFont::HintingMode::None;
    ready = font.init(data, length, MEASURED_AT) && font.setRenderOptions(options);
  }

  bool isReady() const { return ready; }

  // False when the face lacks a letter.
  bool measure(const std::string& text, Extent& out) {
    out = {};
    int pen = 0;
    return eachLetter(text, MEASURED_AT, [&](const uint32_t cp, const int kerning) {
      freeink::font::FtFont::GlyphMetrics metrics;
      if (!font.hasGlyph(cp) || !font.metrics26_6(cp, MEASURED_AT * 64, metrics)) return false;
      pen += kerning + metrics.advance26_6;
      out.width = (pen + 63) / 64;
      if (metrics.height > 0) {
        out.above = std::max<int>(out.above, metrics.top);
        out.below = std::max<int>(out.below, metrics.height - metrics.top);
      }
      return true;
    });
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

struct Run {
  std::string text;
  bool little;
  int size;
  Extent extent;  // at size
};
using Line = std::vector<Run>;

struct Range {
  size_t first;
  size_t end;
};

// The fewest lines that hold the widths, each as even as the others can be.
// Empty when one is wider than the line.
std::vector<Range> breakLines(const std::vector<int>& widths, const int space, const int width) {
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
        const uint32_t sum = best[start] + gap * gap;
        if (sum < next[end]) {
          next[end] = sum;
          from[end] = static_cast<uint16_t>(start);
        }
      }
    }
    best = std::move(next);
    starts.push_back(std::move(from));
  }
  std::vector<Range> lines(starts.size());
  size_t end = count;
  for (size_t line = lines.size(); line-- > 0;) {
    lines[line] = {starts[line][end], end};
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
      if (!face(word.little).measure(word.text, extents.emplace_back())) return false;
    }

    const int screenHeight = renderer.getScreenHeight();
    Extent by;
    if (!italics.measure(author, by)) return false;
    const int authorSize = std::min(width / 16, width * MEASURED_AT / std::max(1, by.width));
    if (authorSize < width / 26) return false;
    by = by.at(authorSize);
    const int bookFont = titleFont::canShow(renderer, AUTHOR_FONT_ID, title.c_str()) ? AUTHOR_FONT_ID : UI_10_FONT_ID;
    const std::string book = renderer.truncatedText(bookFont, title.c_str(), width);
    const int bookHeight = book.empty() ? 0 : renderer.getLineHeight(bookFont);
    constexpr int CREDIT_GAP = 32;
    const int credit = CREDIT_GAP + bookHeight + (author.empty() ? 0 : authorSize * 5 / 4);

    const int room = screenHeight * 7 / 8 - credit;
    if (!layBig(room) && !layEven(room)) return false;

    renderer.clearScreen();
    int y = (screenHeight - height - credit) / 2;
    for (const Line& line : lines) {
      int above = 0;
      int below = 0;
      int x = renderer.getScreenWidth() + space;
      for (const Run& run : line) {
        above = std::max(above, run.extent.above);
        below = std::max(below, run.extent.below);
        x -= run.extent.width + space;
      }
      x /= 2;
      const int baseline = step > 0 ? y + step * 3 / 4 : y + above;
      for (const Run& run : line) {
        face(run.little).draw(renderer, run.text, x, baseline, run.size);
        x += run.extent.width + space;
      }
      y += step > 0 ? step : above + below + gap;
    }
    y = (screenHeight + height - credit) / 2 + CREDIT_GAP;
    if (!book.empty()) renderer.drawCenteredText(bookFont, y, book.c_str());
    italics.draw(renderer, author, (renderer.getScreenWidth() - by.width) / 2, y + bookHeight + authorSize * 4 / 5,
                 authorSize);
    return true;
  }

 private:
  Face& face(const bool little) { return little ? italics : capitals; }

  // Every line as wide as it can be, and the little words on small lines of their own.
  bool layBig(const int room) {
    std::vector<Run> runs;
    const int plainSize = width / 8;
    for (size_t first = 0; first < words.size();) {
      const bool little = words[first].little;
      const int size = little ? width / 11 : plainSize;
      std::vector<int> widths;
      size_t end = first;
      for (; end < words.size() && words[end].little == little; ++end) {
        // A word wider than the line gets a smaller line to itself.
        widths.push_back(std::min(width, extents[end].at(size).width));
      }
      for (const Range& range : breakLines(widths, size / 4, width)) {
        Run run{"", little, 0, {}};
        for (size_t i = range.first; i < range.end; ++i) {
          if (!run.text.empty() && !run.text.ends_with("\xE2\x80\x94")) run.text += ' ';  // none after a dash
          run.text += words[first + i].text;
        }
        if (!face(little).measure(run.text, run.extent)) return false;
        // Commas may hang into the gap, so that the capitals stay evenly spaced.
        if (!little) run.extent.below = 0;
        runs.push_back(std::move(run));
      }
      first = end;
    }

    // As large as the room allows. Below the smallest, the contrast is gone.
    for (int largest = width / 3; largest >= width / 10; largest -= 2) {
      const int small = std::clamp(largest * 2 / 5, width / 13, width / 9);
      lines.clear();
      gap = std::clamp(largest / 7, 10, 18);
      step = 0;
      height = -gap;
      for (const Run& run : runs) {
        const int widest = width * MEASURED_AT / std::max(1, run.extent.width);
        if (widest < width / 15) return false;  // one very long word
        const int size = std::min(run.little ? small : largest, widest);
        const Extent extent = run.extent.at(size);
        height += extent.above + extent.below + gap;
        lines.push_back({{run.text, run.little, size, extent}});
      }
      if (height <= room) return true;
    }
    return false;
  }

  // Lines of one size, capitals and italics together.
  bool layEven(const int room) {
    for (int size = width / 8; size >= width / 15; size -= 2) {
      const auto sizeOf = [&](const bool little) { return little ? size * 8 / 7 : size; };
      std::vector<int> widths;
      for (size_t i = 0; i < words.size(); ++i) widths.push_back(extents[i].at(sizeOf(words[i].little)).width);
      space = size / 4;
      step = size * 9 / 8;
      const auto ranges = breakLines(widths, space, width);
      height = static_cast<int>(ranges.size()) * step;
      if (ranges.empty() || height > room) continue;
      lines.clear();
      for (const Range& range : ranges) {
        Line& line = lines.emplace_back();
        for (size_t i = range.first; i < range.end; ++i) {
          const int wordSize = sizeOf(words[i].little);
          line.push_back({words[i].text, words[i].little, wordSize, extents[i].at(wordSize)});
        }
      }
      return true;
    }
    return false;
  }

  const GfxRenderer& renderer;
  Face capitals;
  Face italics;
  std::vector<HeadlineWord> words;
  std::vector<Extent> extents;  // of each word, as measured
  const int width;
  std::vector<Line> lines;
  int height = 0;
  int gap = 0;    // between the ink of two lines
  int step = 0;   // between baselines, or 0 to go by the ink
  int space = 0;  // between runs on a line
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
