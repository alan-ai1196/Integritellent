#pragma once

#include <memory>

#include "include/cef_browser.h"
#include "shell_api/browser_surface.h"

namespace aw::shells::cef
{

  class CefBrowserSurface final : public shell_api::IBrowserSurface
  {
  public:
    explicit CefBrowserSurface(CefRefPtr<CefBrowser> browser);

    int GetIdentifier() const override;
    bool CanGoBack() const override;
    bool CanGoForward() const override;
    bool IsLoading() const override;
    std::string GetMainUrl() const override;
    void LoadUrl(const std::string &url) override;
    void GoBack() override;
    void GoForward() override;
    void Reload() override;
    void StopLoad() override;
    std::shared_ptr<shell_api::IDevtoolsHost> CreateDevtoolsHost() override;

    CefRefPtr<CefBrowser> browser() const { return browser_; }

  private:
    CefRefPtr<CefBrowser> browser_;
  };

} // namespace aw::shells::cef
