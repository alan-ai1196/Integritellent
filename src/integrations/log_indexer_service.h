#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace aw {
namespace store {
class StoreWorker;
}

namespace integrations {

class Snapshotter;

struct LogIndexerStatus {
  std::string state = "idle";
  int64_t last_index_time_ms = 0;
  int64_t last_offset = 0;
  std::string last_error;
};

class LogIndexerService {
 public:
  LogIndexerService(std::shared_ptr<store::StoreWorker> worker,
                    std::filesystem::path actions_path,
                    std::string source,
                    Snapshotter* snapshotter = nullptr);
  ~LogIndexerService();

  LogIndexerService(const LogIndexerService&) = delete;
  LogIndexerService& operator=(const LogIndexerService&) = delete;

  void Start();
  void Stop();
  void RequestReindex(bool from_beginning);
  LogIndexerStatus GetStatus() const;

 private:
  void ThreadMain();

  std::shared_ptr<store::StoreWorker> worker_;
  std::filesystem::path actions_path_;
  std::string source_;
  Snapshotter* snapshotter_ = nullptr;
  std::thread thread_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  bool stopping_ = false;
  bool reindex_requested_ = false;
  bool reindex_from_beginning_ = false;
  LogIndexerStatus status_;
};

}  // namespace integrations
}  // namespace aw
