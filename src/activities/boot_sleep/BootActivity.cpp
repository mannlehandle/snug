#include "BootActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "fontIds.h"
#include "images/snug/SnugLogo.h"
#include "util/ProductName.h"
#include "util/VersionName.h"

void BootActivity::onEnter() {
  Activity::onEnter();

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  renderer.drawImage(SnugLogo, (pageWidth - SNUG_LOGO_SIZE) / 2, pageHeight / 2 - SNUG_LOGO_SIZE / 2 - 24,
                     SNUG_LOGO_SIZE, SNUG_LOGO_SIZE);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, productName(), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 95, tr(STR_BOOTING));
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight - 30, versionName(CROSSPOINT_VERSION).c_str());
  renderer.displayBuffer();
}
