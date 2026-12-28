#include "BookSearchActivity.h"

#include <Epub/TextSearch.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Utf8.h>

#include <algorithm>
#include <cstring>

#include "MappedInputManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr unsigned long UPDATE_MS = 1500;  // between repaints while the first screenful fills
constexpr size_t CHUNK = 4096;

void copyText(char* to, const size_t capacity, const std::string& text) {
  size_t length = std::min(text.size(), capacity - 1);
  while (length > 0 && length < text.size() && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) --length;
  memcpy(to, text.data(), length);
  to[length] = '\0';
}
}  // namespace

BookSearchActivity::BookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                       std::shared_ptr<Epub> epub, std::string query)
    : UiListActivity("BookSearch", renderer, mappedInput), epub(std::move(epub)), query(std::move(query)) {
  title = "\xE2\x80\x9C" + this->query + "\xE2\x80\x9D";
}

void BookSearchActivity::onEnter() {
  UiListActivity::onEnter();
  storage = HalMemory::allocatePsram(sizeof(Match) * MAX_MATCHES);
  if (!storage || !worker.start([this] { search(); })) {
    LOG_ERR("FIND", "No memory to search");
    emptyText = StrId::STR_MEMORY_ERROR;
    done = true;
  }
}

void BookSearchActivity::onExit() {
  worker.stop();
  UiListActivity::onExit();
}

void BookSearchActivity::search() {
  int count = 0;
  int lastToc = -2;
  const int chapters = epub->getSpineItemsCount();
  for (int spine = 0; spine < chapters && count < MAX_MATCHES && !worker.cancelled(); ++spine) {
    const auto item = epub->getSpineItem(spine);
    TextSearch text(query, [&](TextSearch::Match&& match) {
      Match& slot = matches()[count];
      slot.start = match.start;
      slot.end = match.end;
      slot.spineIndex = static_cast<uint16_t>(spine);
      copyText(slot.snippet, sizeof(slot.snippet), match.snippet);
      const int toc = item.tocIndex;
      copyText(slot.chapter, sizeof(slot.chapter),
               toc == lastToc ? "" : (toc >= 0 ? epub->getTocItem(toc).title : std::string(tr(STR_UNNAMED))));
      lastToc = toc;
      found.store(++count, std::memory_order_release);
      return count < MAX_MATCHES && !worker.cancelled();
    });
    if (!text.ready()) {
      emptyText = StrId::STR_MEMORY_ERROR;
      break;
    }
    // Reading ends early on Back as well as on the last match.
    struct Cancellable final : Print {
      TextSearch& text;
      const BackgroundTask& worker;
      Cancellable(TextSearch& text, const BackgroundTask& worker) : text(text), worker(worker) {}
      size_t write(const uint8_t c) override { return write(&c, 1); }
      size_t write(const uint8_t* data, const size_t size) override {
        return worker.cancelled() ? 0 : text.write(data, size);
      }
    } sink{text, worker};
    if (!epub->readItemContentsToStream(item.href, sink, CHUNK, true) && !worker.cancelled() && count < MAX_MATCHES) {
      emptyText = StrId::STR_SEARCH_INCOMPLETE;
      LOG_ERR("FIND", "Could not search chapter %d", spine);
    }
    if (!worker.cancelled() && !text.finish()) emptyText = StrId::STR_SEARCH_INCOMPLETE;
  }
  done = true;
}

void BookSearchActivity::loop() {
  // One screenful is enough to start with; later matches only lengthen the list below it.
  const bool ended = done.load();
  const int count = found.load(std::memory_order_acquire);
  const bool due = painted < ROW_WINDOW && count > painted && millis() - lastUpdate >= UPDATE_MS;
  if ((ended && !finished) || due) {
    RenderLock lock(*this);
    const bool changed = count != painted || count == 0;
    painted = count;
    finished = ended;
    if (ended && count == MAX_MATCHES) title += " (" + std::to_string(count) + "+)";
    lastUpdate = millis();
    if (changed) requestUpdate();
  }
  UiListActivity::loop();
}

void BookSearchActivity::activateIndex(const int index) {
  if (index < 0 || index >= painted) return;
  app.clearTapFlash();
  const Match& match = matches()[index];
  ProgressChangeResult result;
  result.spineIndex = match.spineIndex;
  result.hasVisibleTextOffset = true;
  result.visibleTextOffset = match.start;
  result.visibleTextEnd = match.end;
  setResult(std::move(result));
  finish();
}

void BookSearchActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  if (painted == 0) {
    screen.centeredText(finished ? I18N.get(emptyText) : tr(STR_SEARCHING), screen.theme().bodyText);
    return;
  }

  fui::ListProps props;
  props.count = static_cast<uint16_t>(painted);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 3;
  syncListViewport(screen, props);
  const int first = std::clamp(static_cast<int>(nav.top), 0, std::max(0, painted - ROW_WINDOW));
  const int count = std::min(ROW_WINDOW, painted - first);
  for (int i = 0; i < count; ++i) {
    const Match& match = matches()[first + i];
    rowItems[i] = {};
    rowItems[i].label = match.snippet;
    rowItems[i].sectionHeading = match.chapter[0] ? match.chapter : nullptr;
    rowItems[i].actionValue = static_cast<int16_t>(first + i);
  }
  props.items = rowItems.data();
  props.itemsWindowFirst = static_cast<uint16_t>(first);
  props.itemsWindowCount = static_cast<uint16_t>(count);
  screen.list(props);
}
