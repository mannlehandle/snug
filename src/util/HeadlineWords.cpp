#include "HeadlineWords.h"

#include <Utf8.h>

#include <algorithm>
#include <iterator>
#include <string_view>

namespace {
constexpr std::string_view DASH = "\xE2\x80\x94";
constexpr std::string_view CURLY_APOSTROPHE = "\xE2\x80\x99";

// Articles, prepositions, and the like, in the languages the headline faces can show. Sorted.
constexpr std::string_view LITTLE_WORDS[] = {
    "a",       "about", "al",   "am",   "an",    "and",  "are",  "as",    "at",   "au",   "aux",   "be",
    "because", "been",  "but",  "by",   "con",   "da",   "das",  "de",    "del",  "dem",  "den",   "der",
    "des",     "di",    "die",  "du",   "e",     "een",  "ein",  "eine",  "el",   "en",   "et",    "for",
    "from",    "had",   "has",  "have", "he",    "her",  "het",  "him",   "his",  "i",    "if",    "il",
    "im",      "in",    "into", "is",   "it",    "its",  "la",   "las",   "le",   "les",  "lo",    "los",
    "me",      "mit",   "my",   "nor",  "o",     "of",   "on",   "or",    "os",   "our",  "para",  "per",
    "por",     "pour",  "she",  "so",   "than",  "that", "the",  "their", "them", "then", "there", "these",
    "they",    "this",  "to",   "u",    "um",    "uma",  "un",   "una",   "und",  "une",  "us",    "van",
    "von",     "was",   "we",   "were", "which", "who",  "with", "y",     "you",  "your", "zu",
};

bool isLetter(const unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }

bool isLittle(std::string_view word) {
  const auto isPunctuation = [](const std::string_view text, const size_t at) {
    return !isLetter(static_cast<unsigned char>(text[at]));
  };
  const auto startsOrEndsWithCurly = [](const std::string_view text, const bool start) {
    // U+2018 to U+201F, the curly quotes, and U+2026, the ellipsis.
    if (text.size() < 3) return false;
    const auto* mark = reinterpret_cast<const unsigned char*>(text.data() + (start ? 0 : text.size() - 3));
    return mark[0] == 0xE2 && mark[1] == 0x80 && ((mark[2] >= 0x98 && mark[2] <= 0x9F) || mark[2] == 0xA6);
  };
  while (!word.empty()) {
    if (startsOrEndsWithCurly(word, true)) {
      word.remove_prefix(3);
    } else if (isPunctuation(word, 0)) {
      word.remove_prefix(1);
    } else if (startsOrEndsWithCurly(word, false)) {
      word.remove_suffix(3);
    } else if (isPunctuation(word, word.size() - 1)) {
      word.remove_suffix(1);
    } else {
      break;
    }
  }
  std::string plain(word);
  std::transform(plain.begin(), plain.end(), plain.begin(),
                 [](const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; });
  return std::binary_search(std::begin(LITTLE_WORDS), std::end(LITTLE_WORDS), std::string_view(plain));
}

// Letters or figures, and not just marks.
bool hasLetters(const std::string& text) {
  auto cursor = reinterpret_cast<const unsigned char*>(text.c_str());
  while (const uint32_t cp = utf8NextCodepoint(&cursor)) {
    const bool isMark = cp < '0' || (cp > '9' && cp < 'A') || (cp > 'Z' && cp < 'a') || (cp > 'z' && cp < 0xC0) ||
                        (cp >= 0x2010 && cp <= 0x205E);
    if (!isMark) return true;
  }
  return false;
}

std::string withCurlyApostrophes(const std::string& word) {
  std::string out;
  for (size_t i = 0; i < word.size(); ++i) {
    if (word[i] == '\'' && i > 0 && isLetter(static_cast<unsigned char>(word[i - 1]))) {
      out += CURLY_APOSTROPHE;
    } else {
      out += word[i];
    }
  }
  return out;
}
}  // namespace

std::string inCapitals(const std::string& text) {
  std::string out;
  auto cursor = reinterpret_cast<const unsigned char*>(text.c_str());
  while (const uint32_t cp = utf8NextCodepoint(&cursor)) utf8AppendCodepoint(utf8SmallCapsUpper(cp), out);
  return out;
}

std::vector<HeadlineWord> headlineWords(const std::string& passage) {
  std::vector<HeadlineWord> words;
  const auto add = [&](const std::string& word) {
    if (word.empty()) return;
    // A closing quote after a dash belongs to the dash.
    if (!words.empty() && words.back().text.ends_with(DASH) && !hasLetters(word)) {
      words.back().text += word;
      return;
    }
    const bool little = isLittle(word);
    const std::string text = withCurlyApostrophes(word);
    words.push_back({little ? text : inCapitals(text), little});
  };
  size_t start = 0;
  while (start < passage.size()) {
    const size_t space = std::min(passage.find(' ', start), passage.size());
    while (start < space) {
      const size_t dash = std::min(passage.find(DASH, start), space);
      add(passage.substr(start, dash - start));
      if (dash < space) {
        if (words.empty()) {
          words.push_back({std::string(DASH), true});
        } else {
          words.back().text += DASH;
        }
      }
      start = std::min(dash + DASH.size(), space);
    }
    start = space + 1;
  }
  // Nothing but little words: they are the headline.
  if (std::all_of(words.begin(), words.end(), [](const HeadlineWord& word) { return word.little; })) {
    for (auto& word : words) {
      if (word.text == DASH) continue;
      word.text = inCapitals(word.text);
      word.little = false;
    }
  }
  return words;
}
