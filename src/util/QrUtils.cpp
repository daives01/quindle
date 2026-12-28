#include "QrUtils.h"

#include <HalMemory.h>
#include <Utf8.h>
#include <qrcode.h>

#include <algorithm>
#include <cstring>

#include "Logging.h"

void QrUtils::drawQrCode(const GfxRenderer& renderer, const Rect& bounds, const std::string& textPayload) {
  // The encoder does not check capacity. Use byte-mode limits at ECC_LOW.
  constexpr size_t MAX_QR_CAPACITY = 2953;
  size_t len = textPayload.size();
  const char* payload = textPayload.c_str();
  HalMemory::PsramBuffer truncated;
  if (len > MAX_QR_CAPACITY) {
    len = utf8SafeTruncateBuffer(payload, MAX_QR_CAPACITY);
    truncated = HalMemory::allocatePsram(len + 1);
    if (!truncated) return;
    memcpy(truncated.get(), payload, len);
    truncated[len] = 0;
    payload = reinterpret_cast<const char*>(truncated.get());
  }

  int version = 4;
  if (len > 78) version = 10;
  if (len > 271) version = 20;
  if (len > 858) version = 30;
  if (len > 1732) version = 40;

  auto qrcodeBytes = HalMemory::allocatePsram(qrcode_getBufferSize(version));
  if (!qrcodeBytes) return;

  QRCode qrcode;
  // Initialize the QR code. We use ECC_LOW for max capacity.
  int8_t res = qrcode_initText(&qrcode, qrcodeBytes.get(), version, ECC_LOW, payload);

  if (res == 0) {
    // Determine the optimal pixel size.
    const int maxDim = std::min(bounds.width, bounds.height);

    // In night mode the surrounding UI cannot supply the white four-module quiet zone.
    const bool night = display.isInverted();
    const int margin = night ? 4 : 0;
    int px = maxDim / (qrcode.size + 2 * margin);
    if (px < 1) px = 1;

    // Calculate centering X and Y
    const int qrDisplaySize = qrcode.size * px;
    const int xOff = bounds.x + (bounds.width - qrDisplaySize) / 2;
    const int yOff = bounds.y + (bounds.height - qrDisplaySize) / 2;

    const int border = margin * px;
    const int size = qrDisplaySize + 2 * border;
    if (night) renderer.fillRect(xOff - border, yOff - border, size, size, true);

    // Draw the QR Code
    for (uint8_t cy = 0; cy < qrcode.size; cy++) {
      for (uint8_t cx = 0; cx < qrcode.size; cx++) {
        if (qrcode_getModule(&qrcode, cx, cy)) {
          renderer.fillRect(xOff + px * cx, yOff + px * cy, px, px, !night);
        }
      }
    }
  } else {
    // If it fails (e.g. text too large), log an error
    LOG_ERR("QR", "Text too large for QR Code version %d", version);
  }
}
