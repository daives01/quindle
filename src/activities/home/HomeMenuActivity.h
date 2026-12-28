#pragma once

#include "activities/Activity.h"
#include "components/CoverGridHomeUi.h"
#include "util/ButtonNavigator.h"

// The menu under the button in the top right corner, over the screen it was opened on.
class HomeMenuActivity final : public Activity, private UiAppHost {
 public:
  // showCursor when it was opened with buttons.
  HomeMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool showCursor);
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;

 private:
  static constexpr int MAX_ROWS = 3;
  enum class Row : uint8_t { Files, Opds, Settings };

  void draw(UiScreen& screen);
  void open(int index);
  void moveTo(int index);

  ButtonNavigator buttonNavigator;
  Row rows[MAX_ROWS]{};
  int rowCount = 0;
  int selected = 0;
  int tapped = -1;
  bool showCursor;
  // The release that opened the menu is still there on the first loop.
  volatile bool drawn = false;
};
