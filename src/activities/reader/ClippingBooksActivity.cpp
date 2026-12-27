#include "ClippingBooksActivity.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "EpubReaderClippingListActivity.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

const char* ClippingBooksActivity::headerTitle() const { return tr(STR_CLIPPINGS); }

void ClippingBooksActivity::onEnter() {
  UiListActivity::onEnter();
  load();
  requestUpdate();
}

void ClippingBooksActivity::load() {
  RenderLock lock(*this);
  closeRouting();
  books = ClippingStore::books();
  for (ClippingBook& book : books) {
    if (book.title.empty()) book.title = FsHelpers::getFileNameWithoutExtension(book.path);
  }
  std::sort(books.begin(), books.end(), [](const ClippingBook& a, const ClippingBook& b) {
    if (FsHelpers::naturalLess(a.title, b.title)) return true;
    return !FsHelpers::naturalLess(b.title, a.title) && a.path < b.path;
  });
  counts.clear();
  items.clear();
  counts.reserve(books.size());
  items.reserve(books.size());
  for (const ClippingBook& book : books) {
    counts.push_back(std::to_string(book.count));
    fui::ListItem item;
    item.label = book.title.c_str();
    item.subtitle = book.author.empty() ? nullptr : book.author.c_str();
    item.value = counts.back().c_str();
    item.actionValue = static_cast<int16_t>(items.size());
    items.push_back(item);
  }
  if (nav.selected >= listCount()) nav.selected = std::max(0, listCount() - 1);
  nav.follow(listCount());
}

void ClippingBooksActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  const std::string path = books[index].path;
  if (!CLIPPINGS.loadForBook(path, books[index].title, books[index].author, "epub")) {
    LOG_ERR("CLIP", "Cannot open the clippings of %s", path.c_str());
    return;
  }
  auto list = makeUniqueNoThrow<EpubReaderClippingListActivity>(renderer, mappedInput, Storage.exists(path.c_str()));
  if (!list) {
    LOG_ERR("CLIP", "OOM: clipping list");
    CLIPPINGS.unload();
    return;
  }
  startActivityForResult(std::move(list), [this, path](const ActivityResult& result) {
    CLIPPINGS.unload();
    const auto* passage = result.isCancelled ? nullptr : std::get_if<ProgressChangeResult>(&result.data);
    if (passage) {
      activityManager.goToPassage(path, *passage);
      return;
    }
    load();
    requestUpdate();
  });
}

void ClippingBooksActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  if (books.empty()) {
    screen.centeredText(tr(STR_NO_CLIPPINGS), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}
