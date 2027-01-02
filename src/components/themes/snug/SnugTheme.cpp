#include "SnugTheme.h"

#include <GfxRenderer.h>

#include "components/UITheme.h"

void SnugTheme::drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title, const char* subtitle,
                           const bool backButton) const {
  LyraTheme::drawHeader(renderer, rect, title, subtitle, backButton);
  if (!title || rect.height < SnugMetrics::values.headerHeight) return;
  renderer.fillRect(rect.x + (rect.width - SnugMetrics::HAIRLINE_WIDTH) / 2, rect.y + rect.height - 2,
                    SnugMetrics::HAIRLINE_WIDTH, 1);
}
