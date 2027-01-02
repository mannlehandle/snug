#include <HalStorage.h>
#include <Logging.h>
#include <Serialization.h>

#include "sync/ReadingSessionLog.h"
#include "util/BookCacheUtils.h"
#include "util/BookHistory.h"

namespace {
constexpr uint8_t VERSION = 1;

std::string historyPath(const std::string& bookPath) {
  const std::string cache = getBookCachePath(bookPath);
  return cache.empty() || !Storage.exists(cache.c_str()) ? std::string() : cache + "/history.bin";
}

bool readHistory(const std::string& path, BookHistory& history) {
  HalFile file;
  if (!Storage.exists(path.c_str()) || !Storage.openFileForRead("HIST", path, file)) return false;
  constexpr size_t SIZE = sizeof(VERSION) + sizeof(history.started) + sizeof(history.lastRead) +
                          sizeof(history.seconds) + sizeof(history.furthest);
  if (file.size() != SIZE) return false;
  uint8_t version = 0;
  serialization::readPod(file, version);
  if (version != VERSION) return false;
  serialization::readPod(file, history.started);
  serialization::readPod(file, history.lastRead);
  serialization::readPod(file, history.seconds);
  serialization::readPod(file, history.furthest);
  return true;
}

void writeHistory(const std::string& path, const BookHistory& history) {
  HalFile file;
  if (!Storage.openFileForWrite("HIST", path, file)) {
    LOG_ERR("HIST", "Cannot save %s", path.c_str());
    return;
  }
  serialization::writePod(file, VERSION);
  serialization::writePod(file, history.started);
  serialization::writePod(file, history.lastRead);
  serialization::writePod(file, history.seconds);
  serialization::writePod(file, history.furthest);
}

bool historyFromLog(const std::string& bookPath, BookHistory& history) {
  history = {};
  return readingSessionLog::forEach([&](const readingSessionLog::Session& session) {
    if (bookPath == session.path) history.addSession(session.start, session.seconds, session.fromBp, session.toBp);
  });
}
}  // namespace

BookHistory loadBookHistory(const std::string& bookPath) {
  const std::string path = historyPath(bookPath);
  BookHistory history;
  if (!path.empty() && readHistory(path, history)) return history;
  // An empty one is saved too, so a new book does not read the whole log on every opening.
  if (historyFromLog(bookPath, history) && !path.empty()) writeHistory(path, history);
  return history;
}

void saveBookSession(const std::string& bookPath, const int64_t start, const uint32_t seconds, const uint16_t fromBp,
                     const uint16_t toBp, const bool logged) {
  const std::string path = historyPath(bookPath);
  if (path.empty()) return;
  BookHistory history;
  const bool saved = readHistory(path, history);
  // Left missing when the log cannot be read, to be rebuilt on a later opening.
  if (!saved && !historyFromLog(bookPath, history)) return;
  // A history rebuilt from the log already holds a session that reached it.
  if (saved || !logged) history.addSession(start, seconds, fromBp, toBp);
  writeHistory(path, history);
}
