#pragma once

#include <freertos/FreeRTOS.h>

// Timers guard work that only happens on a device, so they never fire here.
using TimerHandle_t = void*;
inline TimerHandle_t xTimerCreate(const char*, unsigned, int, void*, void (*)(TimerHandle_t)) { return nullptr; }
inline int xTimerStart(TimerHandle_t, unsigned) { return 0; }
inline int xTimerDelete(TimerHandle_t, unsigned) { return 0; }
