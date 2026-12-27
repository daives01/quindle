#include "BuiltinApps.h"

#include <Memory.h>

#include <array>

#include "activities/Activity.h"
#include "activities/libby/LibbyActivity.h"
#include "activities/news/NewsActivity.h"
#include "activities/reader/ClippingBooksActivity.h"
#include "activities/stats/StatsActivity.h"
#include "components/icons/bookmark.h"
#include "components/icons/libby.h"
#include "components/icons/news.h"
#include "components/icons/stats.h"

namespace {
template <typename App>
std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<App>(renderer, mappedInput);
}

// To add one, raise the size.
constexpr std::array<BuiltinApp, 4> APPS{{
    {StrId::STR_LIBBY, LibbyIcon, create<LibbyActivity>},
    {StrId::STR_NEWS, NewsIcon, create<NewsActivity>},
    {StrId::STR_STATS, StatsIcon, create<StatsActivity>},
    {StrId::STR_CLIPPINGS, BookmarkIcon, create<ClippingBooksActivity>},
}};
}  // namespace

std::span<const BuiltinApp> builtinApps() { return APPS; }
