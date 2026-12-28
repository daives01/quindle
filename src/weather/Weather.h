#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The daily forecast for one place, from open-meteo.com. It needs no account; the service sees the
// town typed and its rough position, and only once a place is chosen.
namespace weather {

struct Place {
  std::string name;
  std::string region;
  float latitude = 0;
  float longitude = 0;
  bool fahrenheit = false;

  bool isSet() const { return !name.empty(); }
};

struct Day {
  int64_t date = 0;  // days since 1970
  int high = 0;      // in the unit of the place
  int low = 0;
  int rain = 0;  // chance, percent
  int code = 0;  // WMO weather code
};

struct Forecast {
  Place place;
  int64_t fetchedAt = 0;
  std::vector<Day> days;

  const Day* on(int64_t date) const;
};

Forecast load();
// Sets the place and forgets the old forecast. An empty place turns weather off.
bool setPlace(const Place& place);

// These need Wi-Fi and block.
bool find(const std::string& town, std::vector<Place>& places, const std::function<bool()>& cancelled = nullptr);
bool refresh(int64_t now, const std::function<bool()>& cancelled = nullptr);

}  // namespace weather
