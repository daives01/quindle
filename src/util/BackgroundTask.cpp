#include "BackgroundTask.h"

#include <Arduino.h>
#include <Logging.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
// A TLS handshake that checks certificates is the deepest work here.
constexpr uint32_t STACK_BYTES = 16 * 1024;
}  // namespace

bool BackgroundTask::start(std::function<void()> work) {
  if (running_) return false;
  work_ = std::move(work);
  cancelled_ = false;
  running_ = true;
#if defined(configNUM_CORES) && configNUM_CORES > 1
  constexpr BaseType_t CORE = 1;
#else
  constexpr BaseType_t CORE = 0;
#endif
  if (xTaskCreatePinnedToCore(&BackgroundTask::run, "Background", STACK_BYTES, this, 1, nullptr, CORE) != pdTRUE) {
    LOG_ERR("TASK", "Could not start background work");
    work_ = nullptr;
    running_ = false;
    return false;
  }
  return true;
}

void BackgroundTask::run(void* self) {
  auto& task = *static_cast<BackgroundTask*>(self);
  task.work_();
  task.work_ = nullptr;
  task.running_ = false;  // `task` may be destroyed from here on
  vTaskDelete(nullptr);
}

void BackgroundTask::stop() {
  cancel();
  while (running_) delay(10);
}
