#include "integrations/log_indexer_service.h"

#include <algorithm>
#include <chrono>

#include "integrations/log_indexer.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"

namespace aw::integrations {
namespace {

constexpr int64_t kMaxLinesPerTick = 500;
constexpr int64_t kMaxBytesPerTick = 2 * 1024 * 1024;
constexpr int kBackoffMinMs = 250;
constexpr int kBackoffMaxMs = 2000;

}  // namespace

LogIndexerService::LogIndexerService(std::shared_ptr<store::StoreWorker> worker,
                                     std::filesystem::path actions_path,
                                     std::string source)
    : worker_(std::move(worker)),
      actions_path_(std::move(actions_path)),
      source_(std::move(source)) {}

LogIndexerService::~LogIndexerService() { Stop(); }

void LogIndexerService::Start() {
  if (thread_.joinable()) {
    return;
  }
  thread_ = std::thread([this]() { ThreadMain(); });
}

void LogIndexerService::Stop() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (stopping_) {
      return;
    }
    stopping_ = true;
  }
  cv_.notify_one();
  if (thread_.joinable()) {
    thread_.join();
  }
}

void LogIndexerService::RequestReindex(bool from_beginning) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    reindex_requested_ = true;
    reindex_from_beginning_ = from_beginning;
  }
  cv_.notify_one();
}

void LogIndexerService::ThreadMain() {
  spdlog::info("LogIndexerService thread start");
  int backoff_ms = kBackoffMinMs;

  while (true) {
    bool do_reindex = false;
    bool from_beginning = false;
    {
      std::unique_lock<std::mutex> lock(mu_);
      if (!stopping_ && !reindex_requested_) {
        cv_.wait_for(lock, std::chrono::milliseconds(backoff_ms));
      }
      if (stopping_) {
        break;
      }
      if (reindex_requested_) {
        do_reindex = true;
        from_beginning = reindex_from_beginning_;
        reindex_requested_ = false;
      }
    }

    if (!worker_) {
      backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
      continue;
    }

    auto future = worker_->Post(
        [path = actions_path_, source = source_, do_reindex, from_beginning](
            aw::store::StoreApi& api) {
          return IndexActionsLogIncremental(api, path, source, kMaxLinesPerTick,
                                            kMaxBytesPerTick,
                                            do_reindex && from_beginning);
        });

    LogIndexResult result;
    try {
      result = future.get();
    } catch (const std::exception& e) {
      spdlog::warn("LogIndexerService tick failed: {}", e.what());
      backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
      continue;
    }

    if (!result.ok) {
      spdlog::warn("LogIndexerService tick failed: {}", result.error);
      backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
      continue;
    }

    if (result.stats.lines_read > 0) {
      backoff_ms = kBackoffMinMs;
    } else {
      backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
    }
  }

  spdlog::info("LogIndexerService thread stop");
}

}  // namespace aw::integrations
