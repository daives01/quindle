#include "BootActivity.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>

#include "Branding.h"
#include "CrossPointSettings.h"
#include "fontIds.h"
#include "images/Logo120.h"

void BootActivity::onEnter() {
  Activity::onEnter();

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  display.setInverted(SETTINGS.screenInverted != 0);  // the render task does this for other screens
  renderer.clearScreen();
  renderer.drawImage(Logo120, (pageWidth - 120) / 2, (pageHeight - 120) / 2, 120, 120);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, branding::NAME, true, EpdFontFamily::BOLD);
  renderer.displayBuffer();
}
