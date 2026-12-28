#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

// Curated IANA-style timezone list for the clock. Each entry carries the POSIX
// TZ rule newlib applies in localtime_r(), so zones with daylight saving get
// the correct wall time year-round from a UTC-keeping RTC — the old biased
// quarter-hour UTC offset could not represent DST at all.
//
// APPEND ONLY: CrossPointSettings::clockTimezone persists an index into this
// table, so reordering or removing entries retargets users' saved zones.
struct TimezoneInfo {
  const char* name;     // shown in the picker; city/region names stay untranslated
  const char* posixTz;  // POSIX TZ rule, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"
  int16_t stdOffsetQ;   // standard (non-DST) offset in quarter hours, for display
                        // and for migrating the legacy clockUtcOffsetQ setting
};

namespace timezones {

const TimezoneInfo* table();
size_t count();

// SETTINGS.clockTimezone when valid; otherwise the detected zone, then the legacy clockUtcOffsetQ
// mapped to the first entry with the same standard offset, falling back to
// UTC. 255 in the setting means automatic.
uint8_t activeIndex();

// Choose a zone by hand, or AUTOMATIC. Saves and applies it.
constexpr uint8_t AUTOMATIC = 255;
void choose(uint8_t index);

// Remember the zone an online service gave for this place, as "America/New_York".
void detected(const char* ianaName);

// Ask ipinfo.io for the zone of this internet connection. It sees the IP address, nothing else.
// Needs Wi-Fi and blocks.
void lookUp(const std::function<bool()>& cancelled);

// Format an entry's standard offset as "UTC+HH:MM" / "UTC-H:MM" / "UTC".
void formatOffset(uint8_t index, char* buf, size_t bufSize);

// Push the active zone's TZ rule into HalClock. Call once at boot after
// settings load, and again whenever clockTimezone changes.
void applyToClock();

}  // namespace timezones
