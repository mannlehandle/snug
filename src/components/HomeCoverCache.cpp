#include "HomeCoverCache.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <Logging.h>

#include <algorithm>

#include "UITheme.h"

namespace fui = freeink::ui;

void HomeCoverCache::begin() {
  // Cover regions do not overlap. Each may widen by one physical byte per row.
  coverCacheCapacity = renderer.getRegionByteSize(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight()) +
                       MAX_COVERS * std::max(renderer.getScreenWidth(), renderer.getScreenHeight());
  coverCache = HalMemory::allocatePsram(coverCacheCapacity);
  if (!coverCache) {
    LOG_ERR("HOME", "PSRAM cover cache unavailable (%u bytes); rendering uncached", unsigned(coverCacheCapacity));
    coverCacheCapacity = 0;
  }
}

void HomeCoverCache::invalidate() {
  coverCacheUsed = 0;
  cachedCovers.fill(CachedCover{});
}

void HomeCoverCache::invalidate(size_t index) {
  if (index < cachedCovers.size()) cachedCovers[index].valid = false;
}

void HomeCoverCache::prepare() {
  const int orientation = static_cast<int>(renderer.getOrientation());
  // Night mode stores images pre-inverted, so a snapshot from the other
  // polarity would paste back as a negative.
  const bool inverted = display.isInverted();
  if (coverCacheOrientation != orientation || coverCacheInverted != inverted) {
    invalidate();
    coverCacheOrientation = orientation;
    coverCacheInverted = inverted;
  }
}

int HomeCoverCache::thumbWidth(const std::string& path) {
  int width = 0;
  if (!path.empty() && Storage.openFileForRead("HOME", path, coverFile)) {
    if (coverBitmap.parseHeaders() == BmpReaderError::Ok && coverBitmap.getWidth() > 0) {
      width = renderer.bitmapWidth(coverBitmap);
    }
    coverFile.close();
  }
  return width;
}

void HomeCoverCache::roundCorners(const fui::Rect rect) const {
  constexpr int INNER = CORNER_RADIUS - 1;
  const int right = rect.x + rect.width - 1;
  const int bottom = rect.y + rect.height - 1;
  for (int dy = 0; dy < CORNER_RADIUS; ++dy) {
    for (int dx = 0; dx < CORNER_RADIUS; ++dx) {
      const int tx = INNER - dx;
      const int ty = INNER - dy;
      const int distance = tx * tx + ty * ty;
      // Border and shadow meet here, so the border's inner edge is filled too.
      if (distance > (INNER - 2) * (INNER - 2)) renderer.drawPixel(right - dx, bottom - dy, true);
      if (distance <= INNER * INNER) continue;
      renderer.drawPixel(rect.x + dx, rect.y + dy, false);
      renderer.drawPixel(right - dx, rect.y + dy, false);
      renderer.drawPixel(rect.x + dx, bottom - dy, false);
    }
  }
  renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, 2, CORNER_RADIUS, true);
}

bool HomeCoverCache::paint(fui::Rect rect, size_t index, const std::string& path, const Frame frame) {
  if (index >= cachedCovers.size()) return false;
  auto& cached = cachedCovers[index];
  uint8_t* const cacheData = coverCache.get();
  if (coverCache && cached.valid && cached.rect.x == rect.x && cached.rect.y == rect.y &&
      cached.rect.width == rect.width && cached.rect.height == rect.height &&
      renderer.copyBufferToRegion(rect.x, rect.y, rect.width, rect.height, cacheData + cached.offset, cached.bytes)) {
    return true;
  }
  cached.valid = false;
  bool drawn = false;
  if (!path.empty() && Storage.openFileForRead("HOME", path, coverFile)) {
    if (coverBitmap.parseHeaders() == BmpReaderError::Ok && coverBitmap.getWidth() > 0 && coverBitmap.getHeight() > 0) {
      // The art nudges a few px right of center; the spine below hugs its
      // left edge either way.
      constexpr int ART_SHIFT = 3;
      const bool bound = frame == Frame::BoundBook;
      // White art pixels are transparent, and a rounded cover sits on its own shadow.
      if (!bound) renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
      drawn = GUI.drawCoverThumbFill(renderer, coverBitmap, Rect{rect.x, rect.y, rect.width, rect.height},
                                     bound ? ART_SHIFT : 0);
      if (drawn && bound) {
        renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
        // False spine glued to the art's left edge (centered art means that
        // edge moves with each cover's fit margin): a dark band with a
        // dithered crease makes every cover read as a bound book. Drawn here
        // so the PSRAM snapshot below captures it.
        const int artLeft =
            std::max<int>(rect.x, rect.x + (rect.width - renderer.bitmapWidth(coverBitmap)) / 2 + ART_SHIFT);
        renderer.fillRect(artLeft, rect.y, 3, rect.height);
        renderer.fillRectDither(artLeft + 3, rect.y, 2, rect.height, Color::LightGray);
      }
    }
    coverFile.close();
  }
  if (!drawn) {
    GUI.drawCoverPlaceholder(renderer, Rect{rect.x, rect.y, rect.width, rect.height});
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
  }
  if (frame == Frame::Rounded) roundCorners(rect);
  if (coverCache) {
    const size_t needed = renderer.getRegionByteSize(rect.x, rect.y, rect.width, rect.height);
    if (needed > cached.bytes && needed <= coverCacheCapacity - coverCacheUsed) {
      cached.offset = coverCacheUsed;
      cached.bytes = needed;
      coverCacheUsed += needed;
    }
    if (needed > 0 && needed <= cached.bytes) {
      cached.rect = rect;
      cached.valid =
          renderer.copyRegionToBuffer(rect.x, rect.y, rect.width, rect.height, cacheData + cached.offset, cached.bytes);
    }
  }
  return true;  // The cover slot is painted, including fallback art.
}
