#pragma once

namespace aw::shell_api
{

  class IWindowHost
  {
  public:
    virtual ~IWindowHost() = default;

    virtual void ActivateWindow() = 0;
    virtual void RequestClose() = 0;
  };

} // namespace aw::shell_api
