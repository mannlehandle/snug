#include "HighlightPoster.h"

#include <Utf8.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "fontIds.h"
#include "util/HeadlineWords.h"

namespace {
struct Size {
  int capitals;
  int italics;
  int step;
  int space;
};
constexpr Size SIZES[] = {{HEADLINE_28_FONT_ID, ASIDE_32_FONT_ID, 65, 14},
                          {HEADLINE_22_FONT_ID, ASIDE_25_FONT_ID, 52, 11},
                          {HEADLINE_15_FONT_ID, ASIDE_17_FONT_ID, 37, 8}};
constexpr int8_t LABEL_TRACKING = 1;
constexpr int RULE_GAP = 32;
constexpr int LABEL_GAP = 12;

bool canShow(const GfxRenderer& renderer, const int fontId, const std::string& text) {
  const auto& fonts = renderer.getFontMap();
  const auto font = fonts.find(fontId);
  if (font == fonts.end()) return false;
  auto cursor = reinterpret_cast<const unsigned char*>(text.c_str());
  while (const uint32_t cp = utf8NextCodepoint(&cursor)) {
    if (!font->second.hasCodepoint(cp)) return false;
  }
  return true;
}

// Calls place(word, x) for each word and returns the width of them all. The
// small capitals are letterspaced, so their word spaces are wider than the face's own.
template <typename Place>
int layLabel(const GfxRenderer& renderer, const std::string& text, const Place& place) {
  constexpr int SPACE = 7;
  int x = 0;
  size_t start = 0;
  while (start < text.size()) {
    const size_t end = std::min(text.find(' ', start), text.size());
    const std::string word = text.substr(start, end - start);
    if (x > 0) x += SPACE;
    place(word, x);
    x += renderer.getTextAdvanceX(LABEL_9_FONT_ID, word.c_str(), EpdFontFamily::REGULAR, LABEL_TRACKING);
    start = end + 1;
  }
  return x;
}

int labelWidth(const GfxRenderer& renderer, const std::string& text) {
  return layLabel(renderer, text, [](const std::string&, int) {});
}

void drawLabel(const GfxRenderer& renderer, const int left, const int y, const std::string& text) {
  layLabel(renderer, text, [&](const std::string& word, const int x) {
    renderer.drawText(LABEL_9_FONT_ID, left + x, y, word.c_str(), true, EpdFontFamily::REGULAR,
                      BidiUtils::BidiBaseDir::AUTO, LABEL_TRACKING);
  });
}

struct Line {
  size_t first;
  size_t end;
  int width;
};

// The fewest lines that hold the words, each as even as the others can be.
// Empty when a word, or a word and its dash, is wider than the line, or when it takes more than most lines.
std::vector<Line> breakLines(const std::vector<HeadlineWord>& words, const std::vector<int>& widths, const int space,
                             const int width, const int most) {
  // Pieces that must stay on one line.
  std::vector<Line> pieces;
  for (size_t i = 0; i < words.size(); ++i) {
    if (words[i].staysWithPrevious && !pieces.empty()) {
      pieces.back().end = i + 1;
      pieces.back().width += space + widths[i];
    } else {
      pieces.push_back({i, i + 1, widths[i]});
    }
    if (pieces.back().width > width) return {};
  }

  // best[end] is the smallest sum of squared gaps for the first `end` pieces in the current number of lines.
  const size_t count = pieces.size();
  constexpr uint32_t NEVER = UINT32_MAX;
  std::vector<uint32_t> best(count + 1, NEVER);
  best[0] = 0;
  std::vector<std::vector<uint16_t>> starts;
  while (best[count] == NEVER) {
    if (static_cast<int>(starts.size()) == most) return {};
    std::vector<uint32_t> next(count + 1, NEVER);
    std::vector<uint16_t> from(count + 1, 0);
    for (size_t end = 1; end <= count; ++end) {
      int lineWidth = -space;
      for (size_t start = end; start-- > 0;) {
        lineWidth += space + pieces[start].width;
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

  std::vector<Line> lines(starts.size());
  size_t end = count;
  for (size_t line = lines.size(); line-- > 0;) {
    const size_t start = starts[line][end];
    int lineWidth = -space;
    for (size_t i = start; i < end; ++i) lineWidth += space + pieces[i].width;
    lines[line] = {pieces[start].first, pieces[end - 1].end, lineWidth};
    end = start;
  }
  return lines;
}
}  // namespace

bool drawHighlightPoster(const GfxRenderer& renderer, const std::string& passage, const std::string& title,
                         const std::string& author) {
  const auto words = headlineWords(passage);
  if (words.empty()) return false;
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int margin = screenWidth / 14;
  const int width = screenWidth - margin * 2;

  std::string book = inCapitals(title);
  std::string by = inCapitals(author);
  if (!canShow(renderer, LABEL_9_FONT_ID, book) || !canShow(renderer, LABEL_9_FONT_ID, by)) return false;
  const auto shorten = [&](const std::string& text) {
    return labelWidth(renderer, text) <= width ? text
                                               : renderer.truncatedText(LABEL_9_FONT_ID, text.c_str(), width * 4 / 5);
  };
  book = shorten(book);
  by = shorten(by);
  const int labelStep = renderer.getLineHeight(LABEL_9_FONT_ID);
  const bool oneLabelLine = labelWidth(renderer, book) + labelWidth(renderer, by) + margin <= width;
  const int footer = RULE_GAP + 2 + LABEL_GAP + labelStep * (oneLabelLine ? 1 : 2);

  for (const Size& size : SIZES) {
    std::vector<int> widths;
    widths.reserve(words.size());
    for (const auto& word : words) {
      const int font = word.little ? size.italics : size.capitals;
      if (!canShow(renderer, font, word.text)) return false;
      widths.push_back(renderer.getTextAdvanceX(font, word.text.c_str(), EpdFontFamily::REGULAR));
    }
    const int room = screenHeight - screenHeight / 6 - footer;
    const auto lines = breakLines(words, widths, size.space, width, room / size.step);
    if (lines.empty()) continue;
    const int height = static_cast<int>(lines.size()) * size.step;

    renderer.clearScreen();
    int y = (screenHeight - height - footer) / 2;
    for (const Line& line : lines) {
      int x = (screenWidth - line.width) / 2;
      const int baseline = y + size.step * 4 / 5;
      for (size_t i = line.first; i < line.end; ++i) {
        const int font = words[i].little ? size.italics : size.capitals;
        renderer.drawText(font, x, baseline - renderer.getFontAscenderSize(font), words[i].text.c_str());
        x += widths[i] + size.space;
      }
      y += size.step;
    }
    y += RULE_GAP;
    renderer.fillRect(margin, y, width, 2);
    y += 2 + LABEL_GAP;
    if (oneLabelLine) {
      drawLabel(renderer, margin, y, by);
      drawLabel(renderer, screenWidth - margin - labelWidth(renderer, book), y, book);
    } else {
      drawLabel(renderer, (screenWidth - labelWidth(renderer, book)) / 2, y, book);
      drawLabel(renderer, (screenWidth - labelWidth(renderer, by)) / 2, y + labelStep, by);
    }
    return true;
  }
  return false;
}
