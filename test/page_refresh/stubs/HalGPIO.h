#pragma once
enum { EPD_SCLK, EPD_MOSI, EPD_CS, EPD_DC, EPD_RST, EPD_BUSY };

struct HalGPIO {
  enum class WakeupReason { PowerButton, AfterFlash, Other, None };
  bool deviceIsX3() const { return false; }
  WakeupReason getWakeupReason() const { return WakeupReason::None; }
};
inline HalGPIO gpio;
