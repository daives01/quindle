#pragma once

namespace otahealth {
// Confirm a freshly installed image once it has mounted the card and painted a
// real screen. Until then a reset makes the bootloader return to the previous
// app. Cheap to call every loop: does nothing after the first healthy call.
void confirmOnce(bool healthy);
}  // namespace otahealth
