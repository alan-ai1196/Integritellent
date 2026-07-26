#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "runtime/log_event_sink.h"
#include "shell_api/task_runner.h"
#include "store/dtos.h"

namespace aw {
class MainWindow;

namespace store {
class StoreWorker;
}

namespace integrations {

class Snapshotter final : public runtime::ILogEventSink {
 public:
  struct PendingEvent {
    int64_t last_ts_ms = 0;
    std::string reason;
    std::string event_key;
  };

  Snapshotter(std::shared_ptr<store::StoreWorker> worker,
              std::shared_ptr<shell_api::ITaskRunner> task_runner,
              MainWindow* main_window);
  ~Snapshotter() override;

  Snapshotter(const Snapshotter&) = delete;
  Snapshotter& operator=(const Snapshotter&) = delete;

  void OnLogEvent(const store::LogEventIndexRow& row) override;

 private:
  void FlushIfDue(uint64_t generation);

  std::shared_ptr<store::StoreWorker> worker_;
  std::shared_ptr<shell_api::ITaskRunner> task_runner_;
  MainWindow* main_window_ = nullptr;
  std::mutex mu_;
  std::optional<PendingEvent> pending_;
  std::atomic<uint64_t> generation_{0};
  // Owns the in-flight auto-snapshot capture context. Capture callbacks only
  // hold weak references, so this member is what keeps the capture alive until
  // Finish() (or one of its timeouts) releases it; resetting it on destruction
  // turns any still-pending capture callbacks into no-ops.
  std::shared_ptr<void> active_capture_;
  // Cleared on destruction so delayed FlushIfDue tasks posted with a raw `this`
  // capture cannot run against a destroyed Snapshotter.
  std::shared_ptr<std::atomic<bool>> alive_ =
      std::make_shared<std::atomic<bool>>(true);
};

}  // namespace integrations
}  // namespace aw
