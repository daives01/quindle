#pragma once

#include <cstdint>

#include "esp_err.h"

#define RTC_DATA_ATTR

// The desktop never sleeps, so it never wakes from a timer either.
enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_TIMER };
inline esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause() { return ESP_SLEEP_WAKEUP_UNDEFINED; }
inline esp_err_t esp_sleep_enable_timer_wakeup(uint64_t) { return ESP_OK; }
