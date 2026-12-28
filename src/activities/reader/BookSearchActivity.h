#pragma once

#include <Epub.h>
#include <HalMemory.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>

#include "activities/UiListActivity.h"
#include "util/BackgroundTask.h"

// Every place a phrase stands in the open book. The reader must leave the Epub alone while this is
// open: the search reads it from another task.
class BookSearchActivity final : public UiListActivity {
 public:
  BookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<Epub> epub,
                     std::string query);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool preventAutoSleep() override { return worker.running(); }

 private:
  static constexpr int MAX_MATCHES = 200;
  static constexpr int ROW_WINDOW = 16;

  struct Match {
    uint32_t start;
    uint32_t end;
    uint16_t spineIndex;
    char chapter[80];  // empty when it is the chapter of the match before
    char snippet[256];
  };

  void search();  // on the worker
  Match* matches() const { return reinterpret_cast<Match*>(storage.get()); }

  int listCount() const override { return painted; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return title.c_str(); }

  std::shared_ptr<Epub> epub;
  std::string query;
  std::string title;
  HalMemory::PsramBuffer storage;
  std::array<freeink::ui::ListItem, ROW_WINDOW> rowItems{};
  BackgroundTask worker;
  std::atomic<int> found{0};                            // matches below this are complete
  std::atomic<StrId> emptyText{StrId::STR_NO_MATCHES};  // what a search that found nothing says
  std::atomic<bool> done{false};
  int painted = 0;  // matches the list shows; changed under RenderLock
  bool finished = false;
  unsigned long lastUpdate = 0;
};
