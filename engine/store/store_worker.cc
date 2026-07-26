#include "store/store_worker.h"

#include <chrono>
#include <mutex>
#include <string>

#include "spdlog/spdlog.h"
#include "sqlite3.h"
#include "store/store_seed.h"

namespace aw::store
{
  namespace
  {
    // A clean shutdown drains the queue and returns in well under a second. Anything
    // slower is worth a log line so a stuck task is visible in support bundles.
    constexpr long long kStopSlowWarnMs = 3000;
  } // namespace

  StoreWorker::StoreWorker(StoreDbConfig config) : config_(std::move(config))
  {
    thread_ = std::jthread([this](std::stop_token stop_token)
                           { ThreadMain(stop_token); });
  }

  StoreWorker::~StoreWorker() { StopAndJoin(); }

  void StoreWorker::InterruptActiveDb()
  {
    std::lock_guard<std::mutex> lock(db_mu_);
    if (active_db_)
    {
      sqlite3_interrupt(active_db_);
    }
  }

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
    cv_.notify_all();

    // Unblock a long-running or lock-contended statement so the worker thread can
    // observe the stop request instead of waiting out its busy timeout.
    InterruptActiveDb();

    // The join is unconditional. The worker thread reads tasks_, mu_, cv_ and
    // stopping_, so detaching it would leave those references dangling once this
    // object is destroyed. A slow stop is logged rather than abandoned.
    const auto stop_started = std::chrono::steady_clock::now();
    thread_.join();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - stop_started)
                             .count();
    if (elapsed > kStopSlowWarnMs)
    {
      spdlog::warn("STORE_WORKER_STOP_SLOW elapsed_ms={}", elapsed);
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

    // Publish the handle only after Open() produced one, otherwise every shutdown
    // interrupt would be a no-op against a null connection.
    {
      std::lock_guard<std::mutex> lock(db_mu_);
      active_db_ = db.db();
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

    // Retire and close the handle under db_mu_ so a shutdown interrupt racing this
    // point either runs against a live connection or sees nullptr, never a closed one.
    {
      std::lock_guard<std::mutex> lock(db_mu_);
      active_db_ = nullptr;
      db.Close();
    }
  }

} // namespace aw::store
