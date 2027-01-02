#include "ReadingListStore.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <utility>

namespace {
void writeBook(JsonObject obj, const ReadingListStore::Book& book) {
  obj["path"] = book.path;
  obj["title"] = book.title;
  obj["author"] = book.author;
}

ReadingListStore::Book readBook(JsonObjectConst obj) {
  return {obj["path"] | "", obj["title"] | "", obj["author"] | ""};
}
}  // namespace

void ReadingListStore::save() const {
  if (!saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
}

void ReadingListStore::toJson(JsonDocument& doc) const {
  if (!current.path.empty()) writeBook(doc["current"].to<JsonObject>(), current);
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& book : books) writeBook(arr.add<JsonObject>(), book);
}

bool ReadingListStore::fromJson(JsonVariantConst doc) {
  current = readBook(doc["current"]);
  books.clear();
  for (JsonObjectConst obj : doc["books"].as<JsonArrayConst>()) {
    if (isFull()) break;
    Book book = readBook(obj);
    if (!book.path.empty() && !isCurrent(book.path) && !contains(book.path)) books.push_back(std::move(book));
  }
  return true;
}

bool ReadingListStore::contains(const std::string& path) const {
  return std::any_of(books.begin(), books.end(), [&](const Book& book) { return book.path == path; });
}

bool ReadingListStore::add(const std::string& path, const std::string& title, const std::string& author) {
  if (isFull() || isCurrent(path) || contains(path)) return false;
  books.push_back({path, title, author});
  save();
  return true;
}

bool ReadingListStore::removeByPath(const std::string& path) {
  const auto it = std::find_if(books.begin(), books.end(), [&](const Book& book) { return book.path == path; });
  if (it == books.end()) return false;
  books.erase(it);
  save();
  return true;
}

void ReadingListStore::pruneMissing() {
  const size_t before = books.size();
  books.erase(
      std::remove_if(books.begin(), books.end(), [](const Book& book) { return !Storage.exists(book.path.c_str()); }),
      books.end());
  if (books.size() != before) save();
}

bool ReadingListStore::move(const int from, const int to) {
  if (from < 0 || from >= getCount() || to < 0 || to >= getCount() || from == to) return false;
  if (from < to) {
    std::rotate(books.begin() + from, books.begin() + from + 1, books.begin() + to + 1);
  } else {
    std::rotate(books.begin() + to, books.begin() + from, books.begin() + from + 1);
  }
  save();
  return true;
}

bool ReadingListStore::setCurrent(const std::string& path, const std::string& title, const std::string& author,
                                  const bool keepPrevious) {
  if (path.empty() || isCurrent(path)) return false;
  Book next{path, title, author};  // first: the arguments may belong to a listed book
  books.erase(std::remove_if(books.begin(), books.end(), [&](const Book& book) { return book.path == next.path; }),
              books.end());
  Book previous = std::exchange(current, std::move(next));
  if (keepPrevious && !previous.path.empty() && !isFull()) books.insert(books.begin(), std::move(previous));
  save();
  return true;
}

bool ReadingListStore::clearCurrent() {
  if (current.path.empty()) return false;
  current = {};
  save();
  return true;
}

void ReadingListStore::forget(const std::string& path) {
  if (isCurrent(path)) {
    clearCurrent();
  } else {
    removeByPath(path);
  }
}

void ReadingListStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  if (isCurrent(oldPath)) {
    current.path = newPath;
    save();
    return;
  }
  const auto it = std::find_if(books.begin(), books.end(), [&](const Book& book) { return book.path == oldPath; });
  if (it == books.end()) return;
  it->path = newPath;
  save();
}
