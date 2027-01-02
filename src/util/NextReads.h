#pragma once

#include <LibraryIndexFile.h>

#include <cstddef>
#include <vector>

#include "RecentBooksStore.h"

// Fill the home screen's row after books.front(), the current book.

// Takes finished books off the reading list.
void pruneFinishedUpNext();

// The reading list, in order. A finished book leaves the list here.
void appendUpNext(std::vector<RecentBook>& books, size_t maxBooks);

// Unread books from the library index chosen by the current book: up to two by
// the same author, then its folder (shelf), then anything else. The picks stay
// put until the current book changes or one of them is opened. record is scratch.
void appendSuggestions(std::vector<RecentBook>& books, size_t maxBooks, library::LibraryIndexFile& index,
                       library::ClixRecord& record);
