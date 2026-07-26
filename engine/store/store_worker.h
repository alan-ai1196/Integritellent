#pragma once

#include <condition_variable>
#include <deque>
#include <future>
#include <functional>
#include <mutex>
#include <stop_token>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

#include "store/store_api.h"
#include "store/store_db.h"

struct sqlite3;

namespace aw::store {

class StoreWorker {
 public:
  explicit StoreWorker(StoreDbConfig config = StoreDbConfig{});
  ~StoreWorker();

  StoreWorker(const StoreWorker&) = delete;
  StoreWorker& operator=(const StoreWorker&) = delete;

  template <typename Func>
  auto Post(Func fn) -> std::future<decltype(fn(std::declval<StoreApi&>()))> {
    using R = decltype(fn(std::declval<StoreApi&>()));
    std::unique_lock<std::mutex> lock(mu_);
    if (stopping_) {
      std::promise<R> promise;
      promise.set_exception(
          std::make_exception_ptr(std::runtime_error("StoreWorker is stopped")));
      return promise.get_future();
    }
    auto task = std::make_shared<std::packaged_task<R(StoreApi&)>>(
        [this, fn = std::move(fn)](StoreApi& api) mutable -> R {
          if (!init_error_.empty()) {
            throw std::runtime_error(init_error_);
          }
          if constexpr (std::is_void_v<R>) {
            fn(api);
            return;
          } else {
            return fn(api);
          }
        });
    auto future = task->get_future();
    tasks_.emplace_back([task](StoreApi& api) mutable { (*task)(api); });
    lock.unlock();
    cv_.notify_one();
    return future;
  }

  void StopAndJoin();

 private:
  void ThreadMain(std::stop_token stop_token);

  // Interrupts the in-flight sqlite3 statement, if any, so the worker thread can
  // observe the stop request instead of blocking on a long query or a busy lock.
  void InterruptActiveDb();

  StoreDbConfig config_;
  std::jthread thread_;
  std::mutex mu_;
  std::condition_variable cv_;
  bool stopping_ = false;
  std::deque<std::function<void(StoreApi&)>> tasks_;
  std::string init_error_;

  // Guards `active_db_`. The worker thread closes the connection while holding
  // this mutex, so a concurrent InterruptActiveDb() can never touch a closed
  // handle. sqlite3_interrupt() does not block, so holding the mutex across the
  // call is safe.
  std::mutex db_mu_;
  sqlite3* active_db_ = nullptr;
};

}  // namespace aw::store
