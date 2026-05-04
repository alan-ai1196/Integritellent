#include "store/store_worker.h"

#include <chrono>
#include <future>
#include <string>

#include "spdlog/spdlog.h"
#include "store/store_seed.h"

namespace aw::store
{

  StoreWorker::StoreWorker(StoreDbConfig config) : config_(std::move(config))
  {
    thread_ = std::jthread([this](std::stop_token stop_token)
                           { ThreadMain(stop_token); });
  }

  StoreWorker::~StoreWorker() { StopAndJoin(); }

  void StoreWorker::StopAndJoin()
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
        spdlog::warn("STORE_WORKER_STOP_TIMEOUT");
        // Thread will be left running but we continue shutdown
        if (thread_.joinable())
        {
          thread_.detach();
        }
      }
    }
  }

  void StoreWorker::ThreadMain(std::stop_token stop_token)
  {
    spdlog::info("StoreWorker thread start");

    StoreDb db(config_);
    const auto open_result = db.Open();
    if (!open_result.ok)
    {
      init_error_ = open_result.error.empty() ? "failed to open workspace db"
                                              : open_result.error;
      spdlog::error("StoreWorker open failed: {}", init_error_);
    }

    StoreApi api(&db);
    std::string seed_error;
    if (!SeedWorkspace(api, &seed_error))
    {
      if (seed_error.empty())
      {
        seed_error = "unknown error";
      }
      spdlog::warn("Workspace seed failed: {}", seed_error);
    }

    while (true)
    {
      std::function<void(StoreApi &)> task;
      {
        std::unique_lock<std::mutex> lock(mu_);
        cv_.wait(lock, [&]()
                 { return stop_token.stop_requested() || stopping_ || !tasks_.empty(); });
        if ((stop_token.stop_requested() || stopping_) && tasks_.empty())
        {
          spdlog::info("StoreWorker queue drained");
          break;
        }
        task = std::move(tasks_.front());
        tasks_.pop_front();
      }
      task(api);
    }

    spdlog::info("StoreWorker thread stop");
  }

} // namespace aw::store
