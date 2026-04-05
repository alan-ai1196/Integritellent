#pragma once

#include "shell_api/task_runner.h"

namespace aw::shells::cef
{

  class CefTaskRunner final : public shell_api::ITaskRunner
  {
  public:
    CefTaskRunner() = default;
    ~CefTaskRunner() override = default;

    void Post(std::function<void()> fn) override;
    void PostDelayed(std::chrono::milliseconds delay, std::function<void()> fn) override;
  };

} // namespace aw::shells::cef
