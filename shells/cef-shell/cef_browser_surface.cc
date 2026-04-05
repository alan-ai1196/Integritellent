#include "cef_browser_surface.h"

#include <utility>

#include "cef-shell/devtools_client.h"

namespace aw::shells::cef
{
  namespace
  {
    class DevtoolsHostAdapter final : public shell_api::IDevtoolsHost
    {
    public:
      explicit DevtoolsHostAdapter(CefRefPtr<bridge::DevToolsClient> impl)
          : impl_(std::move(impl))
      {
      }

      void Execute(const std::string &method,
                   const nlohmann::json &params,
                   ResultCallback callback) override
      {
        if (!impl_)
        {
          callback(false, nlohmann::json::object(), "devtools unavailable");
          return;
        }
        impl_->Execute(method, params, std::move(callback));
      }

      void Detach() override
      {
        if (impl_)
        {
          impl_->Detach();
        }
      }

    private:
      CefRefPtr<bridge::DevToolsClient> impl_;
    };
  } // namespace

  CefBrowserSurface::CefBrowserSurface(CefRefPtr<CefBrowser> browser)
      : browser_(std::move(browser))
  {
  }

  int CefBrowserSurface::GetIdentifier() const
  {
    return browser_ ? browser_->GetIdentifier() : 0;
  }

  bool CefBrowserSurface::CanGoBack() const
  {
    return browser_ && browser_->CanGoBack();
  }

  bool CefBrowserSurface::CanGoForward() const
  {
    return browser_ && browser_->CanGoForward();
  }

  bool CefBrowserSurface::IsLoading() const
  {
    return browser_ && browser_->IsLoading();
  }

  std::string CefBrowserSurface::GetMainUrl() const
  {
    if (!browser_)
    {
      return {};
    }
    const auto frame = browser_->GetMainFrame();
    return frame ? frame->GetURL().ToString() : std::string();
  }

  void CefBrowserSurface::LoadUrl(const std::string &url)
  {
    if (!browser_)
    {
      return;
    }
    const auto frame = browser_->GetMainFrame();
    if (frame)
    {
      frame->LoadURL(url);
    }
  }

  void CefBrowserSurface::GoBack()
  {
    if (browser_)
    {
      browser_->GoBack();
    }
  }

  void CefBrowserSurface::GoForward()
  {
    if (browser_)
    {
      browser_->GoForward();
    }
  }

  void CefBrowserSurface::Reload()
  {
    if (browser_)
    {
      browser_->Reload();
    }
  }

  void CefBrowserSurface::StopLoad()
  {
    if (browser_)
    {
      browser_->StopLoad();
    }
  }

  std::shared_ptr<shell_api::IDevtoolsHost> CefBrowserSurface::CreateDevtoolsHost()
  {
    if (!browser_)
    {
      return nullptr;
    }
    return std::make_shared<DevtoolsHostAdapter>(new bridge::DevToolsClient(browser_));
  }

} // namespace aw::shells::cef
