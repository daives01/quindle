#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "activities/UiTabListActivity.h"
#include "components/OptionPopup.h"
#include "news/NewsSync.h"
#include "util/BackgroundTask.h"

// Articles from RSS and Atom feeds: saved on refresh, read offline in the normal reader.
class NewsActivity final : public UiTabListActivity {
 public:
  // `resume` goes back to the list an article was opened from.
  NewsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool resume = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&& lock) override;
  bool preventAutoSleep() override { return worker.running(); }
  bool popupOpen() const override { return popup.isActive(); }

 protected:
  int tabCount() const override { return TABS; }
  int activeTab() const override { return tab; }
  const char* tabLabel(int index) const override;
  void onTabAction(int index) override;
  void stepTab(int direction) override;
  int listCount() const override { return static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void onBackButton() override;

 private:
  enum Tab { UNREAD, STARRED, FEEDS, TABS };
  enum class Job { None, Refresh, Add };
  static constexpr freeink::ui::ActionId ACTION_REFRESH = ACTION_TAB_USER;

  struct Row {
    uint32_t id = 0;  // an article or a feed; 0 is "Add Feed"
    std::string title;
    std::string detail;
    std::string value;
  };

  bool showsFeeds() const { return tab == FEEDS && openFeed == 0; }
  void showTab(int index);
  void rebuild();
  void saveAndRebuild();
  void openArticle(uint32_t id);
  void articleMenu(uint32_t id);
  void feedMenu(uint32_t id);
  void renameFeed(uint32_t id);
  void removeFeed(uint32_t id);

  void begin(Job next);
  void startWork();
  void workFinished();
  void updateStatus();
  void typeAddress();
  void chooseFeed();
  void message(StrId text, bool canEdit);

  news::Store store;
  news::Sync sync;
  int tab = UNREAD;
  uint32_t openFeed = 0;
  bool resume;

  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> items;
  OptionPopup popup;

  Job job = Job::None;
  std::string typed;                    // the address being added
  std::vector<news::FeedLink> choices;  // feeds found on a page
  news::Sync::Result result = news::Sync::Result::Ok;
  std::string status;
  int shownPosition = -1;
  size_t refreshCount = 0;

  BackgroundTask worker;  // last: it stops before anything it uses goes away
};
