#include "ReadingListStore.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>

void ReadingListStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& book : books) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = book.path;
    obj["title"] = book.title;
    obj["author"] = book.author;
  }
}

bool ReadingListStore::fromJson(JsonVariantConst doc) {
  books.clear();
  for (JsonObjectConst obj : doc["books"].as<JsonArrayConst>()) {
    if (isFull()) break;
    Book book{obj["path"] | "", obj["title"] | "", obj["author"] | ""};
    if (!book.path.empty() && !contains(book.path)) books.push_back(std::move(book));
  }
  return true;
}

bool ReadingListStore::contains(const std::string& path) const {
  return std::any_of(books.begin(), books.end(), [&](const Book& book) { return book.path == path; });
}

bool ReadingListStore::add(const std::string& path, const std::string& title, const std::string& author) {
  if (isFull() || contains(path)) return false;
  books.push_back({path, title, author});
  if (!saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
  return true;
}

bool ReadingListStore::removeByPath(const std::string& path) {
  const auto it = std::find_if(books.begin(), books.end(), [&](const Book& book) { return book.path == path; });
  if (it == books.end()) return false;
  books.erase(it);
  if (!saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
  return true;
}

void ReadingListStore::pruneMissing() {
  const size_t before = books.size();
  books.erase(
      std::remove_if(books.begin(), books.end(), [](const Book& book) { return !Storage.exists(book.path.c_str()); }),
      books.end());
  if (books.size() != before && !saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
}

bool ReadingListStore::move(const int from, const int to) {
  if (from < 0 || from >= getCount() || to < 0 || to >= getCount() || from == to) return false;
  if (from < to) {
    std::rotate(books.begin() + from, books.begin() + from + 1, books.begin() + to + 1);
  } else {
    std::rotate(books.begin() + to, books.begin() + from, books.begin() + from + 1);
  }
  if (!saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
  return true;
}

void ReadingListStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  const auto it = std::find_if(books.begin(), books.end(), [&](const Book& book) { return book.path == oldPath; });
  if (it == books.end()) return;
  it->path = newPath;
  if (!saveToFile()) LOG_ERR("RLS", "Failed to save the reading list");
}
