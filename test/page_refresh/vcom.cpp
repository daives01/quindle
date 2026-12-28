#include "src/driver/UcVcom.h"

namespace freeink {
uint8_t ucVcomFromHistory(uint8_t fallback) { return fallback; }
bool ucRecordVcomReading(EpdBus&, ucvcom::Window) { return true; }
}  // namespace freeink
