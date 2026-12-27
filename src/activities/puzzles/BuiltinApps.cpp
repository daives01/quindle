#include "BuiltinApps.h"

#include <Memory.h>

#include <array>

#include "activities/Activity.h"

namespace {
template <typename App>
std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<App>(renderer, mappedInput);
}

// To add one, raise the size: std::array<BuiltinApp, 1> APPS{{{StrId::STR_APPS, AppsIcon, create<ExampleActivity>}}};
constexpr std::array<BuiltinApp, 0> APPS{};
}  // namespace

std::span<const BuiltinApp> builtinApps() { return APPS; }
