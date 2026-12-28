#include "NewsActivity.h"

#include <FontCacheManager.h>
#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <ctime>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/CatalogScreens.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"
#include "components/icons/newsIcons.h"
#include "util/PluginEvents.h"

namespace fui = freeink::ui;
using news::Sync;

namespace {

constexpr unsigned long LONG_PRESS_MS = 1000;

// Where the reader left the list to read an article.
struct {
  int tab = 0;
  uint32_t feed = 0;
  int top = 0;
} lastPlace;

bool wifiConnected() { return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0); }

void wifiOff() {
  if (WiFi.getMode() == WIFI_MODE_NULL) return;
  // Plugins that never ask for Wi-Fi themselves send what they have queued.
  if (WiFi.status() == WL_CONNECTED) pluginevents::drain(nullptr, 4, {4, 3000});
  WiFi.disconnect(false);
  delay(30);
  WiFi.mode(WIFI_OFF);
}

std::string dayOf(const int64_t date) {
  const time_t at = static_cast<time_t>(date);
  struct tm utc{};
  gmtime_r(&at, &utc);
  char day[16];
  strftime(day, sizeof(day), "%d %b", &utc);
  return day[0] == '0' ? day + 1 : day;
}

}  // namespace

NewsActivity::NewsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool resume)
    : UiTabListActivity("News", renderer, mappedInput, true),
      sync(store, [this] { return worker.cancelled(); }),
      resume(resume) {}

void NewsActivity::onEnter() {
  RenderLock lock(*this);
  store.load();
  tab = store.feeds.empty() ? FEEDS : UNREAD;
  if (resume) {
    tab = lastPlace.tab;
    openFeed = store.feed(lastPlace.feed) ? lastPlace.feed : 0;
  }
  UiTabListActivity::onEnter();
  app.on(
      ACTION_REFRESH,
      [](const fui::ActionEvent&, void* user) {
        auto* self = static_cast<NewsActivity*>(user);
        self->app.clearTapFlash();
        self->begin(Job::Refresh);
      },
      this);
  rebuild();
  if (resume) activeNav().top = std::clamp(lastPlace.top, 0, std::max(0, listCount() - 1));
}

void NewsActivity::onExit() {
  Activity::onExit();
  worker.stop();
  wifiOff();
}

const char* NewsActivity::tabLabel(const int index) const {
  if (index == UNREAD) return tr(STR_NEWS_UNREAD);
  return index == STARRED ? tr(STR_NEWS_STARRED) : tr(STR_NEWS_FEEDS);
}

void NewsActivity::onTabAction(const int index) {
  app.clearTapFlash();
  showTab(index);
}

void NewsActivity::stepTab(const int direction) { showTab((tab + (direction > 0 ? 1 : TABS - 1)) % TABS); }

void NewsActivity::showTab(const int index) {
  RenderLock lock(*this);
  tab = index;
  openFeed = 0;
  activeNav().reset();
  rebuild();
}

// Call with the render lock held.
void NewsActivity::rebuild() {
  closeRouting();
  rows.clear();
  items.clear();
  if (!store.available()) {
    status = tr(STR_FILE_OPEN_FAILED);
    requestUpdate();
    return;
  }
  if (showsFeeds()) {
    for (const news::Feed& feed : store.feeds) {
      const int unread = store.unread(feed.id);
      rows.push_back(
          {feed.id, feed.title, feed.failed ? tr(STR_NEWS_FAILED) : "", unread ? std::to_string(unread) : ""});
    }
    rows.push_back({0, tr(STR_NEWS_ADD), "", ""});
  } else {
    for (const news::SavedArticle& article : store.articles) {
      if (!article.epubUrl.empty()) continue;
      if (tab == UNREAD ? article.read : tab == STARRED ? !article.starred : article.feed != openFeed) continue;
      std::string detail = dayOf(article.date);
      if (tab != FEEDS) detail = store.feed(article.feed)->title + " · " + detail;
      rows.push_back(
          {article.id, article.title, std::move(detail), tab == UNREAD || article.read ? "" : tr(STR_NEWS_NEW)});
    }
  }
  items.reserve(rows.size());
  for (const Row& row : rows) {
    fui::ListItem item;
    item.label = row.title.c_str();
    if (!row.detail.empty()) item.subtitle = row.detail.c_str();
    if (!row.value.empty()) item.value = row.value.c_str();
    if (showsFeeds()) item.icon = fui::bitmapFromIcon(row.id ? icon_rss_24 : icon_plus_24);
    item.actionValue = static_cast<int16_t>(items.size());
    items.push_back(item);
  }
  auto& nav = activeNav();
  nav.selected = std::min(nav.selected.load(), listCount());
  nav.top = std::min<int>(nav.top, std::max(0, listCount() - 1));
  requestUpdate();
}

void NewsActivity::saveAndRebuild() {
  const bool saved = store.save();
  rebuild();
  if (!saved) message(StrId::STR_CARD_WRITE_ERROR, false);
}

void NewsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  const uint32_t id = rows[index].id;
  if (!showsFeeds()) return openArticle(id);
  if (id == 0) {
    typed.clear();
    return typeAddress();
  }
  RenderLock lock(*this);
  openFeed = id;
  activeNav().reset(cursorHidden() ? 0 : 1);
  rebuild();
}

void NewsActivity::openArticle(const uint32_t id) {
  news::SavedArticle* article = store.article(id);
  if (!article) return;
  lastPlace = {tab, openFeed, activeNav().top};
  const std::string path = article->path();
  if (!article->read) {
    RenderLock lock(*this);
    article->read = true;
    if (!store.save()) {
      rebuild();
      popup.showConfirm("", "", tr(STR_CARD_WRITE_ERROR), tr(STR_OPEN), tr(STR_CANCEL), true, [this, path](bool open) {
        if (open) onSelectBook(path);
      });
      requestUpdate();
      return;
    }
  }
  onSelectBook(path);
}

void NewsActivity::onRowLongPress(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  const uint32_t id = rows[index].id;
  if (!showsFeeds()) {
    articleMenu(id);
  } else if (id != 0) {
    feedMenu(id);
  }
}

void NewsActivity::articleMenu(const uint32_t id) {
  const news::SavedArticle* article = store.article(id);
  if (!article) return;
  const char* options[] = {article->starred ? tr(STR_NEWS_UNSTAR) : tr(STR_NEWS_STAR),
                           article->read ? tr(STR_NEWS_MARK_UNREAD) : tr(STR_NEWS_MARK_READ)};
  popup.show("", article->title.c_str(), options, 2, 0, [this, id](const int choice) {
    news::SavedArticle* chosen = store.article(id);
    if (!chosen) return;
    RenderLock lock(*this);
    bool& flag = choice == 0 ? chosen->starred : chosen->read;
    flag = !flag;
    saveAndRebuild();
  });
  requestUpdate();
}

void NewsActivity::feedMenu(const uint32_t id) {
  const news::Feed* feed = store.feed(id);
  if (!feed) return;
  const char* options[] = {tr(STR_NEWS_MARK_ALL_READ), tr(STR_RENAME), tr(STR_NEWS_REMOVE_FEED)};
  popup.show("", feed->title.c_str(), options, 3, 0, [this, id](const int choice) {
    if (choice == 1) return renameFeed(id);
    if (choice == 2) return removeFeed(id);
    RenderLock lock(*this);
    for (news::SavedArticle& article : store.articles) article.read = article.read || article.feed == id;
    saveAndRebuild();
  });
  requestUpdate();
}

void NewsActivity::renameFeed(const uint32_t id) {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_RENAME), store.feed(id)->title, 80);
  if (!keyboard) return LOG_ERR("NEWS", "OOM: keyboard");
  startActivityForResult(std::move(keyboard), [this, id](const ActivityResult& answer) {
    news::Feed* feed = store.feed(id);
    if (answer.isCancelled || !feed) return;
    const std::string& name = std::get<KeyboardResult>(answer.data).text;
    if (name.empty()) return;
    RenderLock lock(*this);
    feed->title = name;
    saveAndRebuild();
  });
}

void NewsActivity::removeFeed(const uint32_t id) {
  popup.showConfirm(tr(STR_NEWS_REMOVE_FEED), store.feed(id)->title.c_str(), "", tr(STR_REMOVE), tr(STR_CANCEL), false,
                    [this, id](const bool remove) {
                      if (!remove) return;
                      RenderLock lock(*this);
                      store.removeFeed(id);
                      saveAndRebuild();
                    });
  requestUpdate();
}

void NewsActivity::typeAddress() {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_NEWS_ADDRESS), typed, 500, InputType::Url);
  if (!keyboard) return LOG_ERR("NEWS", "OOM: keyboard");
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& answer) {
    if (answer.isCancelled) return;
    typed = std::get<KeyboardResult>(answer.data).text;
    if (typed.empty()) return;
    if (news::addressesFor(typed).empty()) return message(StrId::STR_NEWS_NOT_FOUND, true);
    begin(Job::Add);
  });
}

void NewsActivity::chooseFeed() {
  std::vector<std::string> names;
  names.reserve(choices.size());
  for (const news::FeedLink& link : choices) names.push_back(link.title.empty() ? link.url : link.title);
  popup.show(StrId::STR_NEWS_CHOOSE, std::move(names), 0, [this](const int choice) {
    typed = choices[choice].url;
    begin(Job::Add);
  });
  requestUpdate();
}

void NewsActivity::message(const StrId text, const bool canEdit) {
  if (canEdit) {
    popup.showConfirm("", "", I18N.get(text), tr(STR_NEWS_EDIT_ADDRESS), tr(STR_CANCEL), true, [this](const bool edit) {
      if (edit) typeAddress();
    });
  } else {
    const char* options[] = {tr(STR_OK_BUTTON)};
    popup.showMessage("", I18N.get(text), options, 1, 0, [](int) {});
  }
  requestUpdate();
}

void NewsActivity::begin(const Job next) {
  if (worker.running() || !store.available() || (next == Job::Refresh && store.feeds.empty())) return;
  if (wifiConnected()) {
    job = next;
    return startWork();
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) return message(StrId::STR_MEMORY_ERROR, false);
  job = next;
  startActivityForResult(std::move(wifi), [this](const ActivityResult& answer) {
    if (!answer.isCancelled) startWork();
  });
}

void NewsActivity::startWork() {
  {
    RenderLock lock(*this);
    closeRouting();
    if (auto* fonts = renderer.getFontCacheManager()) fonts->releaseSdFontCaches();
    status = tr(STR_LOADING);
    shownPosition = -1;
    refreshCount = store.feeds.size();
  }
  const bool started =
      worker.start([this] { result = job == Job::Refresh ? sync.refresh() : sync.add(typed, choices); });
  if (!started) {
    RenderLock lock(*this);
    job = Job::None;
    status.clear();
    rebuild();
    return message(StrId::STR_MEMORY_ERROR, false);
  }
  requestUpdate();
}

void NewsActivity::updateStatus() {
  if (job != Job::Refresh || shownPosition == sync.position() || worker.cancelled()) return;
  shownPosition = sync.position();
  RenderLock lock(*this);
  status = std::to_string(shownPosition + 1) + "/" + std::to_string(refreshCount);
  requestUpdate();
}

void NewsActivity::workFinished() {
  const Job done = job;
  job = Job::None;
  {
    RenderLock lock(*this);
    if (done == Job::Add && result == Sync::Result::Ok && choices.empty()) {
      tab = FEEDS;
      openFeed = sync.added();
      activeNav().reset(cursorHidden() ? 0 : 1);
    }
    status.clear();
    rebuild();
  }
  switch (result) {
    case Sync::Result::Ok:
      if (done == Job::Add && !choices.empty()) chooseFeed();
      break;
    case Sync::Result::NoConnection:
      message(StrId::STR_CONNECTION_FAILED, done == Job::Add);
      break;
    case Sync::Result::NotFound:
      message(StrId::STR_NEWS_NOT_FOUND, true);
      break;
    case Sync::Result::NoFeed:
      message(StrId::STR_NEWS_NO_FEED, true);
      break;
    case Sync::Result::Card:
      message(StrId::STR_CARD_WRITE_ERROR, false);
      break;
    case Sync::Result::Cancelled:
      break;
  }
}

void NewsActivity::loop() {
  if (job != Job::None) {
    if (worker.running()) {
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        worker.cancel();
      } else {
        updateStatus();
      }
      return;
    }
    // Set but not running: finished, or Wi-Fi was not joined.
    if (status.empty()) {
      job = Job::None;
    } else {
      workFinished();
    }
    return;
  }
  // Kept on while a found feed still has to be chosen.
  if (!popup.isActive()) wifiOff();
  UiTabListActivity::loop();
}

bool NewsActivity::handleCustomInput() {
  return popup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool NewsActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onBackButton();
    return true;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, LONG_PRESS_MS)) {
    onRowLongPress(ringPos() - 1);
    return true;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (cursorHidden()) return true;
    if (ringPos() == 0) {
      begin(Job::Refresh);
    } else {
      activateIndex(ringPos() - 1);
    }
    return true;
  }
  return false;
}

void NewsActivity::onBackButton() {
  if (openFeed == 0) {
    activityManager.goToApps();
    return;
  }
  const auto feed = std::find_if(store.feeds.begin(), store.feeds.end(),
                                 [this](const news::Feed& candidate) { return candidate.id == openFeed; });
  RenderLock lock(*this);
  openFeed = 0;
  activeNav().reset(static_cast<int>(feed - store.feeds.begin()) + 1);
  activeNav().followOnBuild = true;
  rebuild();
}

void NewsActivity::render(RenderLock&& lock) {
  if (popup.processRender(renderer, mappedInput)) return;
  UiTabListActivity::render(std::move(lock));
}

void NewsActivity::buildScreen(UiScreen& screen) {
  const news::Feed* feed = status.empty() && openFeed ? store.feed(openFeed) : nullptr;
  const bool canRefresh = status.empty() && !store.feeds.empty();
  catalogScreenHeader(screen, renderer, feed ? feed->title.c_str() : tr(STR_NEWS),
                      canRefresh ? fui::bitmapFromIcon(icon_refresh_cw_32) : fui::BitmapRef{},
                      canRefresh ? ACTION_REFRESH : fui::NO_ACTION);
  if (!status.empty()) {
    screen.centeredText(status.c_str(), screen.theme().bodyText);
    return;
  }
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(
      fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0, bottomMargin(), 0});
  buildTabBar(screen);
  if (rows.empty()) {
    screen.centeredText(tab == STARRED ? tr(STR_NEWS_NO_STARRED) : tr(STR_NEWS_ALL_READ), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 3;
  props.balanceWrappedLabelWithValue = false;
  props.rowGap = std::max<int16_t>(screen.theme().listRowGap, 6);
  syncTabListViewport(screen, props);
  screen.list(props);
}
