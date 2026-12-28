#include "Weather.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <PersistableStore.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "network/HttpDownloader.h"
#include "news/FeedParser.h"
#include "util/Timezones.h"

namespace weather {
namespace {

constexpr char FILE_PATH[] = "/.crosspoint/weather.json";
constexpr size_t MAX_ANSWER = 32 * 1024;

bool fetchJson(const std::string& url, JsonDocument& doc, const std::function<bool()>& cancelled) {
  std::string answer;
  const bool fetched = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, const size_t length) {
        if (answer.size() + length > MAX_ANSWER) return false;
        answer.append(reinterpret_cast<const char*>(data), length);
        return true;
      },
      "", "", {}, cancelled);
  if (fetched && !deserializeJson(doc, answer)) return true;
  LOG_ERR("WEATHER", "Request failed, HTTP %d", HttpDownloader::lastStatus());
  return false;
}

std::string urlEncoded(const std::string& text) {
  std::string out;
  for (const unsigned char c : text) {
    char encoded[4];
    snprintf(encoded, sizeof(encoded), isalnum(c) ? "%c" : "%%%02X", c);
    out += encoded;
  }
  return out;
}

bool usesFahrenheit(const char* country) {
  constexpr const char* COUNTRIES[] = {"US", "PR", "GU", "VI", "BS", "BZ", "KY", "LR", "PW"};
  return std::any_of(std::begin(COUNTRIES), std::end(COUNTRIES),
                     [country](const char* code) { return strcmp(country, code) == 0; });
}

bool save(const Forecast& forecast) {
  JsonDocument doc;
  const Place& place = forecast.place;
  doc["name"] = place.name;
  doc["region"] = place.region;
  doc["lat"] = place.latitude;
  doc["lon"] = place.longitude;
  doc["f"] = place.fahrenheit;
  doc["at"] = forecast.fetchedAt;
  const JsonArray days = doc["days"].to<JsonArray>();
  for (const Day& day : forecast.days) {
    const JsonArray to = days.add<JsonArray>();
    to.add(day.date);
    to.add(day.high);
    to.add(day.low);
    to.add(day.rain);
    to.add(day.code);
  }
  return PersistableStoreBase::writeDocToFile(FILE_PATH, doc);
}

}  // namespace

const Day* Forecast::on(const int64_t date) const {
  const auto day = std::find_if(days.begin(), days.end(), [date](const Day& d) { return d.date == date; });
  return day == days.end() ? nullptr : &*day;
}

Forecast load() {
  Forecast forecast;
  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(FILE_PATH, doc)) return forecast;
  forecast.place = {doc["name"] | "", doc["region"] | "", doc["lat"] | 0.0f, doc["lon"] | 0.0f, doc["f"] | false};
  forecast.fetchedAt = doc["at"] | int64_t{0};
  for (JsonArrayConst day : doc["days"].as<JsonArrayConst>()) {
    forecast.days.push_back({day[0] | int64_t{0}, day[1] | 0, day[2] | 0, day[3] | 0, day[4] | 0});
  }
  return forecast;
}

bool setPlace(const Place& place) {
  Forecast forecast;
  forecast.place = place;
  return save(forecast);
}

bool find(const std::string& town, std::vector<Place>& places, const std::function<bool()>& cancelled) {
  places.clear();
  JsonDocument doc;
  if (!fetchJson(
          "https://geocoding-api.open-meteo.com/v1/search?count=8&language=en&format=json&name=" + urlEncoded(town),
          doc, cancelled)) {
    return false;
  }
  for (JsonObjectConst found : doc["results"].as<JsonArrayConst>()) {
    Place place;
    place.name = found["name"] | "";
    const char* area = found["admin1"] | "";
    const char* country = found["country"] | "";
    place.region = *area && *country ? std::string(area) + ", " + country : std::string(*area ? area : country);
    place.latitude = found["latitude"] | 0.0f;
    place.longitude = found["longitude"] | 0.0f;
    place.fahrenheit = usesFahrenheit(found["country_code"] | "");
    if (place.isSet()) places.push_back(std::move(place));
  }
  return true;
}

bool refresh(const int64_t now, const std::function<bool()>& cancelled) {
  Forecast forecast = load();
  if (!forecast.place.isSet()) return false;
  char url[320];
  // Two decimals are about a kilometre: enough for the weather.
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&daily=weather_code,temperature_2m_max,"
           "temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=7&temperature_unit=%s",
           forecast.place.latitude, forecast.place.longitude, forecast.place.fahrenheit ? "fahrenheit" : "celsius");
  JsonDocument doc;
  if (!fetchJson(url, doc, cancelled)) return false;
  timezones::detected(doc["timezone"] | "");
  const JsonObjectConst daily = doc["daily"];
  const JsonArrayConst dates = daily["time"];
  forecast.days.clear();
  for (size_t i = 0; i < dates.size(); ++i) {
    // Missing values would otherwise replace the saved forecast with clear skies at 0°.
    if (!daily["temperature_2m_max"][i].is<float>() || !daily["temperature_2m_min"][i].is<float>() ||
        !daily["weather_code"][i].is<int>())
      continue;
    Day day;
    day.date = news::parseFeedDate(dates[i] | "") / 86400;
    day.high = static_cast<int>(std::lround(daily["temperature_2m_max"][i] | 0.0f));
    day.low = static_cast<int>(std::lround(daily["temperature_2m_min"][i] | 0.0f));
    day.rain = daily["precipitation_probability_max"][i] | 0;
    day.code = daily["weather_code"][i] | 0;
    if (day.date > 0) forecast.days.push_back(day);
  }
  if (forecast.days.empty()) return false;
  forecast.fetchedAt = now;
  return save(forecast);
}

}  // namespace weather
