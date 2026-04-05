#include "cef_task_runner.h"

#include <utility>

#include "include/cef_task.h"

namespace aw::shells::cef
{
  namespace
  {

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}

      void Execute() override
      {
        fn_();
      }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

  } // namespace

  void CefTaskRunner::Post(std::function<void()> fn)
  {
    if (!fn)
    {
      return;
    }
    CefPostTask(TID_UI, new LambdaTask(std::move(fn)));
  }

  void CefTaskRunner::PostDelayed(std::chrono::milliseconds delay, std::function<void()> fn)
  {
    if (!fn)
    {
      return;
    }
    CefPostDelayedTask(TID_UI,
                       new LambdaTask(std::move(fn)),
                       static_cast<int64_t>(delay.count()));
  }

} // namespace aw::shells::cef
