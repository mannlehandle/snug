#include "util/BookActions.h"

#include <BookThemes.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <Xtc.h>

#include <cstdio>

#include "CrossPointSettings.h"
#include "ReadingListStore.h"
#include "RecentBooksStore.h"
#include "activities/reader/EpubReaderUtils.h"
#include "activities/reader/ProgressFile.h"
#include "components/UITheme.h"
#include "util/BookHistory.h"
#include "util/BookProgress.h"
#include "util/ReadingTime.h"

namespace {
constexpr char PROGRESS_FILE[] = "/progress.bin";
constexpr char PLACE_FILE[] = "/place-before-read.bin";
constexpr int FINISHED = 100;
constexpr int COVER_HEIGHT = 192;

// Where the book keeps its progress; empty for a file that is not a book.
std::string cachePathFor(const std::string& path) {
  if (FsHelpers::hasReflowableBookExtension(path)) return Epub::findCachePath(path, "/.crosspoint");
  if (!FsHelpers::hasXtcExtension(path)) return {};
  const auto xtc = makeUniqueNoThrow<Xtc>(path, "/.crosspoint");
  return xtc ? xtc->getCachePath() : std::string();
}

bool saveAtEnd(const std::string& path) {
  if (FsHelpers::hasReflowableBookExtension(path)) {
    const auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
    return epub && epub->load(true, true) && epub->getSpineItemsCount() > 0 &&
           EpubReaderUtils::saveProgress(*epub, epub->getSpineItemsCount(), 0, 0);
  }
  const auto xtc = makeUniqueNoThrow<Xtc>(path, "/.crosspoint");
  if (!xtc || !xtc->load() || xtc->getPageCount() == 0) return false;
  xtc->setupCacheDir();
  const uint32_t page = xtc->getPageCount();
  const uint8_t data[4] = {static_cast<uint8_t>(page), static_cast<uint8_t>(page >> 8),
                           static_cast<uint8_t>(page >> 16), static_cast<uint8_t>(page >> 24)};
  return ProgressFile::writeAtomic(xtc->getCachePath(), data, sizeof(data));
}

std::string coverThumb(const std::string& path) {
  const int pixels = UITheme::coverThumbPixels(COVER_HEIGHT);
  if (FsHelpers::hasEpubExtension(path)) {
    const auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
    if (!epub) return {};
    const auto thumb = epub->getThumbBmpPath(pixels);
    return Storage.exists(thumb.c_str()) || epub->generateThumbBmpFromSource(pixels) ? thumb : std::string();
  }
  if (!FsHelpers::hasXtcExtension(path)) return {};
  const auto xtc = makeUniqueNoThrow<Xtc>(path, "/.crosspoint");
  if (!xtc) return {};
  const auto thumb = xtc->getThumbBmpPath(pixels);
  return Storage.exists(thumb.c_str()) || (xtc->load() && xtc->generateThumbBmp(pixels)) ? thumb : std::string();
}
}  // namespace

bool isBookRead(const std::string& path) { return loadBookProgress(path) >= FINISHED; }

bool markBookRead(const std::string& path) {
  if (!isBookRead(path)) {
    const std::string cache = cachePathFor(path);
    if (cache.empty()) return false;
    const std::string progress = cache + PROGRESS_FILE;
    const std::string place = cache + PLACE_FILE;
    if (Storage.exists(place.c_str())) Storage.remove(place.c_str());
    const bool kept = Storage.exists(progress.c_str()) && Storage.rename(progress.c_str(), place.c_str());
    if (!saveAtEnd(path)) {
      LOG_ERR("BOOK", "cannot mark as read: %s", path.c_str());
      if (kept) Storage.rename(place.c_str(), progress.c_str());
      return false;
    }
  }
  READING_LIST.removeByPath(path);
  if (READING_LIST.isCurrent(path)) READING_LIST.clearCurrent();
  if (SETTINGS.removeReadBooksFromRecents) {
    RECENT_BOOKS.removeByPath(path);
  } else {
    RECENT_BOOKS.moveToEnd(path);
  }
  return true;
}

bool markBookUnread(const std::string& path) {
  const std::string cache = cachePathFor(path);
  if (cache.empty()) return false;
  const std::string progress = cache + PROGRESS_FILE;
  const std::string place = cache + PLACE_FILE;
  if (Storage.exists(progress.c_str()) && !Storage.remove(progress.c_str())) return false;
  if (Storage.exists(place.c_str()) && !Storage.rename(place.c_str(), progress.c_str())) {
    LOG_ERR("BOOK", "cannot bring back the place in %s", path.c_str());
  }
  return true;
}

DetailsSpec bookInfo(const std::string& path, const std::string& title, const std::string& author) {
  DetailsSpec spec;
  spec.header = tr(STR_BOOK_INFO);
  spec.title = title;
  spec.author = author;
  spec.showCover = true;
  spec.coverPath = coverThumb(path);

  const int progress = loadBookProgress(path);
  if (progress >= FINISHED) {
    spec.status = tr(STR_BOOK_FINISHED);
  } else if (progress < 0) {
    spec.status = tr(STR_BOOK_NOT_STARTED);
  } else {
    char text[48];
    snprintf(text, sizeof(text), tr(STR_BOOK_PERCENT_READ), progress);
    spec.status = text;
  }
  const BookHistory history = loadBookHistory(path);
  if (!history.empty()) spec.copies = startedOn(history.started);
  if (history.seconds >= 60) spec.holds = readingDuration(history.seconds / 60);

  if (FsHelpers::hasEpubExtension(path)) {
    const auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
    const auto collector = makeUniqueNoThrow<themes::Collector>();
    if (epub && collector) {
      collector->keepBlurb(spec.description);
      if (!epub->loadThemes(*collector)) spec.description.clear();
    }
  }
  if (!spec.description.empty()) spec.descriptionHeading = tr(STR_OPDS_ABOUT_BOOK);
  spec.descriptionHtml = !spec.description.empty();
  spec.actionLabel = progress >= 0 && progress < FINISHED ? tr(STR_RESUME) : tr(STR_OPEN);
  return spec;
}
