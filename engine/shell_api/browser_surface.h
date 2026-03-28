#pragma once

#include <memory>
#include <string>

#include "shell_api/devtools_host.h"

namespace aw::shell_api
{

  class IBrowserSurface
  {
  public:
    virtual ~IBrowserSurface() = default;

    virtual int GetIdentifier() const = 0;
    virtual bool CanGoBack() const = 0;
    virtual bool CanGoForward() const = 0;
    virtual bool IsLoading() const = 0;
    virtual std::string GetMainUrl() const = 0;
    virtual void LoadUrl(const std::string &url) = 0;
    virtual void GoBack() = 0;
    virtual void GoForward() = 0;
    virtual void Reload() = 0;
    virtual void StopLoad() = 0;
    virtual std::shared_ptr<IDevtoolsHost> CreateDevtoolsHost() = 0;
  };

} // namespace aw::shell_api
