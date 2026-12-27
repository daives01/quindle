#pragma once

#include <string>
#include <vector>

#include "ClippingStore.h"
#include "activities/UiListActivity.h"

// Every book with clippings. A book opens its list.
class ClippingBooksActivity final : public UiListActivity {
 public:
  ClippingBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("ClippingBooks", renderer, mappedInput) {}

  void onEnter() override;

 private:
  void load();

  int listCount() const override { return static_cast<int>(books.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override;

  std::vector<ClippingBook> books;
  std::vector<std::string> counts;
  std::vector<freeink::ui::ListItem> items;
};
