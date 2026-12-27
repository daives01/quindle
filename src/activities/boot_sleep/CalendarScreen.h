#pragma once

#include <cstdint>

class GfxRenderer;

// The sleep screen with today's date, the month, the weather and the current book.
namespace calendarscreen {

// Draws without updating the panel. False when the reader does not know the date.
bool draw(const GfxRenderer& renderer);

// Whether a forecast is wanted and the saved one is old.
bool weatherIsOld();

// Seconds until the date and weather on a sleeping reader should be drawn again:
// the next early morning. 0 when the date is unknown.
uint32_t secondsUntilUpdate();

}  // namespace calendarscreen
