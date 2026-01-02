#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "store/dtos.h"

namespace aw {
class MainWindow;

namespace store {
class StoreWorker;
}

namespace integrations {

class Snapshotter {
 public:
  Snapshotter(std::shared_ptr<store::StoreWorker> worker, MainWindow* main_window);

  Snapshotter(const Snapshotter&) = delete;
  Snapshotter& operator=(const Snapshotter&) = delete;

  void OnLogEvent(const store::LogEventIndexRow& row);

 private:
  struct PendingEvent {
    int64_t last_ts_ms = 0;
    std::string reason;
    std::string event_key;
  };

  void FlushIfDue(uint64_t generation);

  std::shared_ptr<store::StoreWorker> worker_;
  MainWindow* main_window_ = nullptr;
  std::mutex mu_;
  std::optional<PendingEvent> pending_;
  std::atomic<uint64_t> generation_{0};
};

}  // namespace integrations
}  // namespace aw
