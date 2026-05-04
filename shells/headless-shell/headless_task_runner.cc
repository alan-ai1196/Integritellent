#include "headless_task_runner.h"

namespace aw::shells::headless
{

  HeadlessTaskRunner::HeadlessTaskRunner()
      : worker_([this]()
                { ThreadMain(); })
  {
  }

  HeadlessTaskRunner::~HeadlessTaskRunner()
  {
    {
      std::lock_guard<std::mutex> lock(mu_);
      stopping_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable())
    {
      worker_.join();
    }
  }

  void HeadlessTaskRunner::Post(std::function<void()> fn)
  {
    PostDelayed(std::chrono::milliseconds(0), std::move(fn));
  }

  void HeadlessTaskRunner::PostDelayed(std::chrono::milliseconds delay, std::function<void()> fn)
  {
    if (!fn)
    {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mu_);
      tasks_.push(Task{
          .due_at = std::chrono::steady_clock::now() + delay,
          .order = next_order_++,
          .fn = std::move(fn),
      });
    }
    cv_.notify_all();
  }

  void HeadlessTaskRunner::ThreadMain()
  {
    std::unique_lock<std::mutex> lock(mu_);
    while (true)
    {
      if (stopping_ && tasks_.empty())
      {
        return;
      }
      if (tasks_.empty())
      {
        cv_.wait(lock, [this]()
                 { return stopping_ || !tasks_.empty(); });
        continue;
      }

      const auto next_due = tasks_.top().due_at;
      if (!stopping_ && std::chrono::steady_clock::now() < next_due)
      {
        cv_.wait_until(lock, next_due, [this, next_due]()
                       { return stopping_ || tasks_.empty() || tasks_.top().due_at < next_due; });
        continue;
      }

      auto task = std::move(tasks_.top());
      tasks_.pop();
      lock.unlock();
      task.fn();
      lock.lock();
    }
  }

} // namespace aw::shells::headless
