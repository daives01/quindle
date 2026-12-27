#include "OvernightRefresh.h"

#include <Arduino.h>
#include <Logging.h>
#include <Memory.h>

#include "libby/Device.h"
#include "libby/Shelf.h"
#include "news/NewsStore.h"
#include "news/NewsSync.h"
#include "util/BackgroundTask.h"
#include "util/BooksFolder.h"

namespace overnight {
namespace {

void refreshNews(const std::function<bool()>& cancelled) {
  const auto store = makeUniqueNoThrow<news::Store>();
  if (!store) return;
  store->load();
  if (!store->available() || store->feeds.empty()) return;
  news::Sync sync(*store, cancelled);
  LOG_INF("NIGHT", "News: %d", static_cast<int>(sync.refresh()));
}

void refreshLibby(const std::function<bool()>& cancelled) {
  const auto device = makeUniqueNoThrow<libby::Device>(cancelled);
  if (!device || !device->libby.load().ok()) return;
  libby::Shelf shelf(device->platform, booksfolder::forNewBooks());
  shelf.load();
  std::vector<libby::Loan> loans;
  libby::Status status = device->prepareClock();
  if (status.ok()) status = device->libby.sync(loans);
  if (status.ok() && !shelf.update(std::move(loans), device->libby.holds(), device->libby.coverage())) {
    status = libby::Error::Card;
  }
  LOG_INF("NIGHT", "Libby: %d", static_cast<int>(status.error));
}

}  // namespace

void refresh(const std::function<bool()>& stop) {
  // The network code needs a deeper stack than the main loop has.
  BackgroundTask worker;
  const bool started = worker.start([&worker] {
    const auto cancelled = [&worker] { return worker.cancelled(); };
    refreshNews(cancelled);
    if (!worker.cancelled()) refreshLibby(cancelled);
  });
  if (!started) return;
  while (worker.running()) {
    if (stop()) worker.cancel();
    delay(50);
  }
}

}  // namespace overnight
