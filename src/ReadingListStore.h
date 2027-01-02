#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <string>
#include <vector>

// "Up next": the book being read, then the books lined up after it, in the order
// the reader chose.
class ReadingListStore : public PersistableStore<ReadingListStore> {
 public:
  static constexpr int MAX_BOOKS = 10;
  struct Book {
    std::string path;
    std::string title;
    std::string author;
  };

  static const char* getFilePath() { return "/.crosspoint/up-next.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  // The book being read; an empty path when there is none. Never in getBooks().
  const Book& getCurrent() const { return current; }
  bool isCurrent(const std::string& path) const { return !path.empty() && current.path == path; }
  const std::vector<Book>& getBooks() const { return books; }
  int getCount() const { return static_cast<int>(books.size()); }
  bool isFull() const { return getCount() >= MAX_BOOKS; }
  bool contains(const std::string& path) const;

  // Each change is saved at once. Returns false when nothing changed.
  bool add(const std::string& path, const std::string& title, const std::string& author);
  bool removeByPath(const std::string& path);
  bool move(int from, int to);
  // Takes the book off the list. keepPrevious puts the one it replaces at the
  // head of the list, when there is room.
  bool setCurrent(const std::string& path, const std::string& title, const std::string& author, bool keepPrevious);
  bool clearCurrent();
  // A book was deleted from the card.
  void forget(const std::string& path);
  // Drop books whose files are no longer on the card.
  void pruneMissing();
  // A book file was renamed or moved on the card.
  void updatePath(const std::string& oldPath, const std::string& newPath);

 private:
  ReadingListStore() = default;
  ~ReadingListStore() = default;
  friend class PersistableStore<ReadingListStore>;

  void save() const;

  Book current;
  std::vector<Book> books;
};

#define READING_LIST ReadingListStore::getInstance()
