#pragma once

#include <atomic>
#include <functional>

// Runs one piece of work off the main loop. The work must not touch the
// screen, input or activities; it reports through atomics that loop() reads.
class BackgroundTask {
 public:
  BackgroundTask() = default;
  ~BackgroundTask() { stop(); }
  BackgroundTask(const BackgroundTask&) = delete;
  BackgroundTask& operator=(const BackgroundTask&) = delete;

  // False while other work is running or when there is no memory.
  bool start(std::function<void()> work);
  bool running() const { return running_; }

  // Asks the work to end early; it has to check cancelled() itself.
  void cancel() { cancelled_ = true; }
  bool cancelled() const { return cancelled_; }
  // Cancels and waits. What the work refers to may be destroyed afterwards.
  void stop();

 private:
  static void run(void* self);

  std::function<void()> work_;
  std::atomic<bool> running_{false};
  std::atomic<bool> cancelled_{false};
};
