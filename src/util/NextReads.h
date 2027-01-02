#pragma once

#include <LibraryIndexFile.h>

#include <cstddef>
#include <string>
#include <vector>

#include "RecentBooksStore.h"

// Fill the home screen's row after books.front(), the current book.

// Settles which book is being read: drops one that is finished or gone, and when
// there is none takes the last opened book, unless that is finished.
void refreshCurrentBook();

// Makes this the book being read. The one it replaces goes to the head of the
// reading list, unless it is finished. No change when that list has no room for it.
void setCurrentBook(const std::string& path, const std::string& title, const std::string& author);

// Takes finished books off the reading list.
void pruneFinishedUpNext();

// The book being read, when it is not already first, then the reading list, in order. A finished book leaves the list
// here.
void appendUpNext(std::vector<RecentBook>& books, size_t maxBooks);

// What to read after finishing finishedPath: the reading list in order, then unread
// books like it. upNextCount says how many came from the list. Changes nothing, so
// the render task may call it.
std::vector<RecentBook> booksToReadAfter(const std::string& finishedPath, size_t maxBooks, size_t& upNextCount);

// Unread books from the library index most like the current book: a shared author
// (at most two books), genre, theme and folder each count. The picks stay put
// until the current book or the library changes, more themes have been read, or
// one of them is opened. record is scratch.
void appendSuggestions(std::vector<RecentBook>& books, size_t maxBooks, library::LibraryIndexFile& index,
                       library::ClixRecord& record);
