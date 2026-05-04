#include "integrations/log_indexer_service.h"

#include <algorithm>
#include <chrono>
#include <future>

#include "integrations/log_indexer.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"

namespace aw::integrations
{
  namespace
  {

    constexpr int64_t kMaxLinesPerTick = 500;
    constexpr int64_t kMaxBytesPerTick = 2 * 1024 * 1024;
    constexpr int kBackoffMinMs = 250;
    constexpr int kBackoffMaxMs = 2000;

    int64_t NowUnixMs()
    {
      return std::chrono::duration_cast<std::chrono::milliseconds>(
                 std::chrono::system_clock::now().time_since_epoch())
          .count();
    }

  } // namespace

  LogIndexerService::LogIndexerService(std::shared_ptr<store::StoreWorker> worker,
                                       std::filesystem::path actions_path,
                                       std::string source,
                                       runtime::ILogEventSink *event_sink)
      : worker_(std::move(worker)),
        actions_path_(std::move(actions_path)),
        source_(std::move(source)),
        event_sink_(event_sink) {}

  LogIndexerService::~LogIndexerService() { Stop(); }

  void LogIndexerService::Start()
  {
    if (thread_.joinable())
    {
      return;
    }
    {
      std::error_code ec;
      const auto abs = std::filesystem::absolute(actions_path_, ec);
      spdlog::info("LOG_INDEXER_SERVICE_START source={} actions_log={}",
                   source_, (ec ? actions_path_ : abs).string());
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      stopping_ = false;
      reindex_requested_ = false;
      reindex_from_beginning_ = false;
      status_.state = "idle";
      status_.last_error.clear();
    }
    thread_ = std::jthread([this](std::stop_token stop_token)
                           { ThreadMain(stop_token); });
  }

  void LogIndexerService::Stop()
  {
    if (!thread_.joinable())
    {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (stopping_)
      {
        return;
      }
      stopping_ = true;
      status_.state = "idle";
    }
    thread_.request_stop();
    cv_.notify_one();
    if (thread_.joinable())
    {
      // Bounded wait for thread to stop
      auto future = std::async(std::launch::async, [this]()
                               {
                                 if (thread_.joinable())
                                 {
                                   thread_.join();
                                 }
                               });
      const auto status = future.wait_for(std::chrono::seconds(3));
      if (status != std::future_status::ready)
      {
        spdlog::warn("LOG_INDEXER_SERVICE_STOP_TIMEOUT");
        // Thread will be left running but we continue shutdown
        if (thread_.joinable())
        {
          thread_.detach();
        }
      }
    }
  }

  void LogIndexerService::RequestReindex(bool from_beginning)
  {
    {
      std::lock_guard<std::mutex> lock(mu_);
      reindex_requested_ = true;
      reindex_from_beginning_ = from_beginning;
    }
    spdlog::info("LOG_INDEXER_REINDEX_REQUESTED source={} from_beginning={}", source_,
                 from_beginning ? "true" : "false");
    cv_.notify_one();
  }

  LogIndexerStatus LogIndexerService::GetStatus() const
  {
    std::lock_guard<std::mutex> lock(mu_);
    return status_;
  }

  void LogIndexerService::ThreadMain(std::stop_token stop_token)
  {
    spdlog::info("LogIndexerService thread start");
    int backoff_ms = kBackoffMinMs;

    while (true)
    {
      bool do_reindex = false;
      bool from_beginning = false;
      {
        std::unique_lock<std::mutex> lock(mu_);
        if (!stop_token.stop_requested() && !stopping_ && !reindex_requested_)
        {
          cv_.wait_for(lock, std::chrono::milliseconds(backoff_ms));
        }
        if (stop_token.stop_requested() || stopping_)
        {
          break;
        }
        if (reindex_requested_)
        {
          do_reindex = true;
          from_beginning = reindex_from_beginning_;
          reindex_requested_ = false;
        }
      }

      if (!worker_)
      {
        {
          std::lock_guard<std::mutex> lock(mu_);
          status_.state = "error";
          status_.last_error = "store worker unavailable";
        }
        backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
        continue;
      }

      auto future = worker_->Post(
          [path = actions_path_, source = source_, do_reindex, from_beginning,
           event_sink = event_sink_](aw::store::StoreApi &api)
          {
            return IndexActionsLogIncremental(api, path, source, kMaxLinesPerTick,
                                              kMaxBytesPerTick,
                                              do_reindex && from_beginning,
                                              event_sink);
          });

      LogIndexResult result;
      try
      {
        result = future.get();
      }
      catch (const std::exception &e)
      {
        spdlog::warn("LogIndexerService tick failed: {}", e.what());
        {
          std::lock_guard<std::mutex> lock(mu_);
          status_.state = "error";
          status_.last_error = e.what();
        }
        backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
        continue;
      }

      if (!result.ok)
      {
        spdlog::warn("LogIndexerService tick failed: {}", result.error);
        {
          std::lock_guard<std::mutex> lock(mu_);
          status_.state = "error";
          status_.last_error = result.error;
        }
        backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
        continue;
      }

      if (result.stats.lines_read > 0)
      {
        backoff_ms = kBackoffMinMs;
      }
      else
      {
        backoff_ms = std::min(backoff_ms * 2, kBackoffMaxMs);
      }

      {
        std::lock_guard<std::mutex> lock(mu_);
        status_.last_index_time_ms = NowUnixMs();
        status_.last_offset = result.stats.last_offset;
        status_.last_error.clear();
        status_.state = (result.stats.lines_read > 0) ? "running" : "idle";
      }
    }

    {
      std::lock_guard<std::mutex> lock(mu_);
      status_.state = "idle";
    }
    spdlog::info("LogIndexerService thread stop");
  }

} // namespace aw::integrations
