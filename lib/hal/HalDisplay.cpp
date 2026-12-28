#include <HalDisplay.h>
#include <HalGPIO.h>

// Global HalDisplay instance
HalDisplay display;

#define SD_SPI_MISO 7

HalDisplay::HalDisplay() : einkDisplay(EPD_SCLK, EPD_MOSI, EPD_CS, EPD_DC, EPD_RST, EPD_BUSY) {}

HalDisplay::~HalDisplay() {}

HalDisplay::Controller HalDisplay::getController() const { return BoardConfig::ACTIVE.displayController; }

void HalDisplay::begin(bool seamless) {
  endTyping();
  graysPromised = textStaged = textPage = baselineStale = false;
  // Both UltraChip controllers take 20 MHz; the SDK's profile is shared with slower parts.
  if (BoardConfig::isX4Pro() && getController() != Controller::SSD1677) BoardConfig::ACTIVE.displaySpiHz = 20000000;
  // Set X3-specific panel mode before initializing.
  if (gpio.deviceIsX3()) {
    einkDisplay.setDisplayX3();
  }

  einkDisplay.begin();

  if (seamless) {
    // Defuse the SDK's X3 _x3InitialFullSyncsRemaining counter (no-op on X4)
    // so the first paint isn't promoted to FULL (~770ms). Skips the wakeup-
    // gated requestResync() below for the same reason.
    einkDisplay.skipInitialResync();
    return;
  }
  // Request resync after specific wakeup events to ensure clean display state.
  const auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton || wakeupReason == HalGPIO::WakeupReason::AfterFlash ||
      wakeupReason == HalGPIO::WakeupReason::Other) {
    einkDisplay.requestResync();
  }
}

void HalDisplay::clearScreen(uint8_t color) const { einkDisplay.clearScreen(color); }

void HalDisplay::drawImage(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           bool fromProgmem) const {
  einkDisplay.drawImage(imageData, x, y, w, h, fromProgmem);
}

EInkDisplay::RefreshMode convertRefreshMode(HalDisplay::RefreshMode mode) {
  switch (mode) {
    case HalDisplay::FULL_REFRESH:
      return EInkDisplay::FULL_REFRESH;
    case HalDisplay::HALF_REFRESH:
      return EInkDisplay::HALF_REFRESH;
    case HalDisplay::FAST_REFRESH:
    default:
      return EInkDisplay::FAST_REFRESH;
  }
}

// The X4 Pro's drivers clean the panel on the first plain refresh after a text page, unless it is a
// reader refresh. A menu over the page is one, so the clean waits for the screen that replaces the book.
HalDisplay::RefreshMode HalDisplay::refreshAfterText(const RefreshMode mode) {
  const bool clean = textGhost && !reading && mode == FAST_REFRESH;
  textGrays = false;
  if (!reading || mode != FAST_REFRESH) textGhost = false;
  return clean ? HALF_REFRESH : mode;
}

void HalDisplay::displayBuffer(HalDisplay::RefreshMode mode, bool turnOffScreen) {
  endTyping();
  restoreBaseline();
  mode = refreshAfterText(mode);
  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.displayBuffer(convertRefreshMode(mode), turnOffScreen);
  plainFrame = !turnOffScreen;
}

bool HalDisplay::beginTyping() {
  return plainFrame && typingRefresh.begin(einkDisplay.getFrameBuffer(), einkDisplay.isInverted());
}

bool HalDisplay::typingPass() { return typingRefresh.start(einkDisplay.getFrameBuffer()); }

bool HalDisplay::displayInPasses() {
  if (!typing()) return false;
  pending = true;
  continuePasses();
  return true;
}

void HalDisplay::continuePasses() {
  if (pending && !typingBusy()) pending = typingPass();
}

void HalDisplay::endTyping() {
  pending = false;
  plainFrame = false;
  typingRefresh.end(einkDisplay.getFrameBuffer());
}

void HalDisplay::displayWindow(uint16_t x, uint16_t y, uint16_t w, uint16_t h, bool turnOffScreen) {
  endTyping();
  restoreBaseline();
  // X4 UC8279 limits the scan. UC8179 Pro/Classic and A4 hold unchanged pixels.
  const auto controller = getController();
  if ((controller == Controller::UC8279 && !gpio.deviceIsX3()) ||
      (controller == Controller::UC8179 && (BoardConfig::isX4Pro() || BoardConfig::isX4Classic())) ||
      BoardConfig::isEegoA4()) {
    einkDisplay.displayWindow(x, y, w, h, turnOffScreen);
    return;
  }
  displayBuffer(FAST_REFRESH, turnOffScreen);
}

void HalDisplay::displayBufferAsync(HalDisplay::RefreshMode mode) {
  endTyping();
  restoreBaseline();
  mode = refreshAfterText(mode);
  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.displayBufferAsyncNoShadow(convertRefreshMode(mode));
}

void HalDisplay::waitRefreshComplete() { einkDisplay.waitRefreshComplete(); }

bool HalDisplay::supportsAsyncRefresh() const { return einkDisplay.supportsAsyncRefresh(); }

HalDisplay::GrayscaleCapabilities HalDisplay::grayscaleCapabilities(GrayscaleMode mode) const {
  return einkDisplay.grayscaleCapabilities(mode);
}

void HalDisplay::setInverted(bool inverted) {
  if (inverted != einkDisplay.isInverted()) {
    endTyping();
    restoreBaseline();
  }
  einkDisplay.setInverted(inverted);
}

bool HalDisplay::isInverted() const { return einkDisplay.isInverted(); }

void HalDisplay::deepSleep() {
  endTyping();
  restoreBaseline();
  einkDisplay.deepSleep();
}

void HalDisplay::controllerIdle() { einkDisplay.controllerIdle(); }

uint8_t* HalDisplay::getFrameBuffer() const { return einkDisplay.getFrameBuffer(); }

uint8_t* HalDisplay::lendFrameBufferStorage(uint32_t* sizeOut) {
  endTyping();
  restoreBaseline();
  return einkDisplay.lendBuildStorage(sizeOut);
}

void HalDisplay::returnFrameBufferStorage() { einkDisplay.returnBuildStorage(); }

bool HalDisplay::displayGrayscaleBase(GrayscaleMode mode, RefreshMode fallback, bool turnOffScreen) {
  endTyping();
  if (mode == GrayscaleMode::Direct && baselineStale && grayscaleCapabilities(mode).supported()) {
    // Neither this refresh nor the clean one after it uses the shown page.
    graysPromised = textStaged = textPage = baselineStale = false;
  } else {
    stageTextPage(mode);
  }
  if (gpio.deviceIsX3() && fallback == HALF_REFRESH) einkDisplay.requestResync();
  return einkDisplay.displayGrayscaleBase(mode, static_cast<EInkDisplay::RefreshMode>(fallback), turnOffScreen);
}

void HalDisplay::displayGrayscaleBase(RefreshMode fallback, bool turnOffScreen) {
  endTyping();
  stageTextPage(GrayscaleMode::Overlay);
  // X3: a HALF fallback means the caller wants a clean base (e.g. the sleep
  // cover, a full-screen swap from arbitrary prior content). Without this, the
  // X3 grayscale base takes its gentle differential happy path and the prior
  // home/reader frame ghosts through the soft aa_pre_bw_mid waveform. Forcing a
  // resync makes displayGrayscaleBase clear first, matching displayBuffer(HALF).
  // The reader's FAST path is deliberately left on the differential path so
  // per-page grayscale stays cheap.
  if (gpio.deviceIsX3() && fallback == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.displayGrayscaleBase(convertRefreshMode(fallback), turnOffScreen);
}

void HalDisplay::preconditionGrayscale() { einkDisplay.preconditionGrayscale(); }

void HalDisplay::preconditionGrayscale(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
  einkDisplay.preconditionGrayscale(x, y, w, h);
}

void HalDisplay::copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer) { einkDisplay.copyGrayscaleLsbBuffers(lsbBuffer); }

void HalDisplay::copyGrayscaleMsbBuffers(const uint8_t* msbBuffer) { einkDisplay.copyGrayscaleMsbBuffers(msbBuffer); }

void HalDisplay::cleanupGrayscaleBuffers(const uint8_t* bwBuffer) {
  if (textPage) {
    baselineStale = true;
    return;
  }
  einkDisplay.cleanupGrayscaleBuffers(bwBuffer);
}

void HalDisplay::restoreBaseline() {
  graysPromised = textStaged = textPage = false;
  if (!baselineStale) return;
  baselineStale = false;
  // The driver restores the page from its own copy, whatever the framebuffer holds by now.
  einkDisplay.cleanupGrayscaleBuffers(einkDisplay.getFrameBuffer());
}

// Only the X4 Pro's UC8279 driver is known to need nothing of the page before when it shows text.
void HalDisplay::stageTextPage(const GrayscaleMode mode) {
  const bool complete = graysPromised;
  graysPromised = false;
  // After a polarity change the driver shows one page another way; supportsAsyncRefresh() tells.
  if (complete && supportsAsyncRefresh() && mode == GrayscaleMode::Overlay && BoardConfig::isX4Pro() &&
      getController() == Controller::UC8279 && grayscaleCapabilities().base == GrayscaleBase::Combined) {
    textStaged = true;
    textPage = false;
  } else {
    restoreBaseline();
  }
}

void HalDisplay::displayGrayBuffer(bool turnOffScreen) {
  einkDisplay.displayGrayBuffer(turnOffScreen);
  if (reading && BoardConfig::isX4Pro()) textGrays = textGhost = true;
  textPage = textStaged;
  if (textPage) baselineStale = false;
}

void HalDisplay::writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* rows, uint16_t yStart, uint16_t numRows) {
  einkDisplay.writeGrayscalePlaneStrip(lsbPlane ? EInkDisplay::GRAY_PLANE_LSB : EInkDisplay::GRAY_PLANE_MSB, rows,
                                       yStart, numRows);
}

uint16_t HalDisplay::getDisplayWidth() const { return einkDisplay.getDisplayWidth(); }

uint16_t HalDisplay::getDisplayHeight() const { return einkDisplay.getDisplayHeight(); }

uint16_t HalDisplay::getDisplayWidthBytes() const { return einkDisplay.getDisplayWidthBytes(); }

uint32_t HalDisplay::getBufferSize() const { return einkDisplay.getBufferSize(); }
