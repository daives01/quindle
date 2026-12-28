#pragma once

#include <array>

#include "ClippingStore.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

class EpubReaderClippingListActivity final : public UiListActivity {
 public:
  // Without the book on the card, clippings can only be read.
  EpubReaderClippingListActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool hasBook = true);

  void onEnter() override;
  void render(RenderLock&&) override;

 private:
  void rebuildRows();
  void refreshRowWindow(int start);
  void openSelected();
  void readSelected();
  void showDeleteConfirmation();
  void deleteSelected();

  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  const char* headerTitle() const override;

  static constexpr int ROW_WINDOW = 8;
  std::array<ClippingStore::Preview, ROW_WINDOW> previews{};
  std::array<freeink::ui::ListItem, ROW_WINDOW> rowItems;
  int windowStart = -1;
  int windowCount = 0;
  OptionPopup confirmPopup;
  bool confirmingDelete = false;
  const bool hasBook;
};
