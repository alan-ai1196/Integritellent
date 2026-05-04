#pragma once

#include <chrono>
#include <functional>

namespace aw::shell_api
{

  class ITaskRunner
  {
  public:
    virtual ~ITaskRunner() = default;

    virtual void Post(std::function<void()> fn) = 0;
    virtual void PostDelayed(std::chrono::milliseconds delay, std::function<void()> fn) = 0;
  };

} // namespace aw::shell_api
