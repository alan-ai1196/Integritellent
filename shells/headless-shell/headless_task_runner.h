#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "shell_api/task_runner.h"

namespace aw::shells::headless
{

  class HeadlessTaskRunner final : public shell_api::ITaskRunner
  {
  public:
    HeadlessTaskRunner();
    ~HeadlessTaskRunner() override;

    void Post(std::function<void()> fn) override;
    void PostDelayed(std::chrono::milliseconds delay, std::function<void()> fn) override;

  private:
    struct Task
    {
      std::chrono::steady_clock::time_point due_at;
      uint64_t order = 0;
      std::function<void()> fn;
    };

    struct TaskCompare
    {
      bool operator()(const Task &lhs, const Task &rhs) const
      {
        if (lhs.due_at != rhs.due_at)
        {
          return lhs.due_at > rhs.due_at;
        }
        return lhs.order > rhs.order;
      }
    };

    void ThreadMain();

    std::mutex mu_;
    std::condition_variable cv_;
    std::priority_queue<Task, std::vector<Task>, TaskCompare> tasks_;
    std::thread worker_;
    bool stopping_ = false;
    uint64_t next_order_ = 0;
  };

} // namespace aw::shells::headless
