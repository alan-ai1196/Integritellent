#pragma once

#include <condition_variable>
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

class LogIndexerService {
 public:
  LogIndexerService(std::shared_ptr<store::StoreWorker> worker,
                    std::filesystem::path actions_path,
                    std::string source);
  ~LogIndexerService();

  LogIndexerService(const LogIndexerService&) = delete;
  LogIndexerService& operator=(const LogIndexerService&) = delete;

  void Start();
  void Stop();
  void RequestReindex(bool from_beginning);

 private:
  void ThreadMain();

  std::shared_ptr<store::StoreWorker> worker_;
  std::filesystem::path actions_path_;
  std::string source_;
  std::thread thread_;
  std::mutex mu_;
  std::condition_variable cv_;
  bool stopping_ = false;
  bool reindex_requested_ = false;
  bool reindex_from_beginning_ = false;
};

}  // namespace integrations
}  // namespace aw
