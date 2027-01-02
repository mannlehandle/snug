#include "util/BookHistory.h"

#include <algorithm>

namespace {
constexpr uint16_t FINISHED_BP = 9900;
constexpr uint16_t BEGINNING_BP = 500;
}  // namespace

void BookHistory::addSession(const int64_t start, const uint32_t sessionSeconds, const uint16_t fromBp,
                             const uint16_t toBp) {
  if (start <= 0) return;
  if (empty() || (furthest >= FINISHED_BP && fromBp < BEGINNING_BP)) *this = BookHistory{start};
  started = std::min(started, start);
  lastRead = std::max(lastRead, start + static_cast<int64_t>(sessionSeconds));
  seconds += sessionSeconds;
  furthest = std::max(furthest, toBp);
}
