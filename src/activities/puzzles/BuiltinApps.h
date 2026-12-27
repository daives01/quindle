#pragma once
#include <I18n.h>

#include <cstdint>
#include <memory>
#include <span>

class Activity;
class GfxRenderer;
class MappedInputManager;

// An app that is part of the firmware. Its tile comes before the Lua apps and cannot be deleted.
struct BuiltinApp {
  StrId name;
  const uint8_t* icon;  // 32x32, as in components/icons/apps.h
  // Null when out of memory.
  std::unique_ptr<Activity> (*create)(GfxRenderer& renderer, MappedInputManager& mappedInput);
};

std::span<const BuiltinApp> builtinApps();
