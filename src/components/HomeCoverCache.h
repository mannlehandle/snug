#pragma once

#include <Bitmap.h>
#include <FreeInkUICore.h>
#include <HalMemory.h>
#include <HalStorage.h>

#include <array>
#include <string>

class GfxRenderer;

// Screen-lifetime thumbnail decoding and PSRAM region snapshots.
class HomeCoverCache {
 public:
  static constexpr size_t MAX_COVERS = 7;
  explicit HomeCoverCache(GfxRenderer& renderer) : renderer(renderer) {}
  void begin();
  void prepare();
  void invalidate();
  void invalidate(size_t index);
  // BoundBook draws a square cover with a false spine. Rounded cuts the corners
  // and leaves the art alone; its lower-right corner shows the drop shadow.
  enum class Frame : uint8_t { BoundBook, Rounded };
  static constexpr int CORNER_RADIUS = 5;
  bool paint(freeink::ui::Rect rect, size_t index, const std::string& path, Frame frame = Frame::BoundBook);
  // Width of a thumbnail in logical pixels, or 0 if it cannot be read.
  int thumbWidth(const std::string& path);

 private:
  void roundCorners(freeink::ui::Rect rect) const;
  struct CachedCover {
    freeink::ui::Rect rect{};
    size_t offset = 0;
    size_t bytes = 0;
    bool valid = false;
  };
  HalMemory::PsramBuffer coverCache;
  std::array<CachedCover, MAX_COVERS> cachedCovers{};
  size_t coverCacheCapacity = 0;
  size_t coverCacheUsed = 0;
  int coverCacheOrientation = -1;
  bool coverCacheInverted = false;

  HalFile coverFile;
  Bitmap coverBitmap{coverFile};
  GfxRenderer& renderer;
};
