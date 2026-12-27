#pragma once

#include <ArduinoJson.h>

#include "NewsSync.h"
#include "util/BackgroundTask.h"

namespace news {

// The feed list on the reader's web page.
class Setup {
 public:
  Setup();

  void describe(JsonDocument& doc) const;
  // False while a feed is being added, or when nothing could be changed.
  bool change(const JsonDocument& request);

 private:
  bool import(JsonArrayConst links);

  Store store;
  Sync sync;
  std::string typed;
  std::vector<FeedLink> choices;
  Sync::Result result = Sync::Result::Ok;
  BackgroundTask worker;  // last: it stops before anything it uses goes away
};

}  // namespace news
