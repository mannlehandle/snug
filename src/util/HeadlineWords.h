#pragma once

#include <string>
#include <vector>

// A passage split for setting as a headline: the words that carry it in capitals,
// and the little ones between them as written.
struct HeadlineWord {
  std::string text;
  bool little;
  bool staysWithPrevious;  // a dash never starts a line
};

std::vector<HeadlineWord> headlineWords(const std::string& passage);

// Capitals for every letter that has one.
std::string inCapitals(const std::string& text);
