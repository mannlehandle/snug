#pragma once

#include <string>

#include "activities/util/DetailsActivity.h"

// What a book's menu can do, on Home and in the Library.

bool isBookRead(const std::string& path);

// Puts the book at its end and takes it off the reading list. Remembers the place it was
// at for markBookUnread(). A book never opened is prepared first, which can take a while.
bool markBookRead(const std::string& path);

// Back to the place from before markBookRead(), or to the beginning.
bool markBookUnread(const std::string& path);

// The details page for a book on the card. Makes its cover picture when there is none yet.
DetailsSpec bookInfo(const std::string& path, const std::string& title, const std::string& author);
