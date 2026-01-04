#include "app/live_browser_manager.h"

#include <algorithm>

#include "spdlog/spdlog.h"

namespace aw
{

  namespace
  {
    CefRect NormalizeBounds(const CefRect &bounds)
    {
      const int width = std::max(1, bounds.width);
      const int height = std::max(1, bounds.height);
      return CefRect(bounds.x, bounds.y, width, height);
    }
  } // namespace

  LiveBrowserManager::LiveBrowserManager(LiveBrowserHost *host) : host_(host) {}

  LivePaneState LiveBrowserManager::GetState()
  {
    auto browser = host_ ? host_->GetLiveBrowser() : nullptr;
    if (browser)
    {
      state_.can_back = browser->CanGoBack();
      state_.can_forward = browser->CanGoForward();
      state_.loading = browser->IsLoading();
      const auto frame = browser->GetMainFrame();
      if (frame)
      {
        const auto url = frame->GetURL();
        if (!url.empty())
        {
          state_.url = url.ToString();
        }
      }
    }
    state_.attached_count = state_.attached ? 1 : 0;
    return state_;
  }

  bool LiveBrowserManager::Attach(const std::string &pane_id,
                                  const std::string &tab_id,
                                  const CefRect &bounds,
                                  std::string *error)
  {
    spdlog::info("live.attach started pane_id={} tab_id={}", pane_id, tab_id);
    if (pane_id.empty() || tab_id.empty())
    {
      if (error)
        *error = "attach requires pane_id and tab_id";
      spdlog::warn("live.attach failed: missing pane_id/tab_id");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.attach failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (state_.attached && state_.pane_id != pane_id)
    {
      std::string detach_error;
      if (!Detach(&detach_error))
      {
        if (error)
          *error = detach_error.empty() ? "failed to detach current live pane" : detach_error;
        spdlog::warn("live.attach failed during detach: {}",
                     error ? *error : "detach failed");
        return false;
      }
    }

    state_.attached = true;
    state_.pane_id = pane_id;
    state_.tab_id = tab_id;
    state_.attach_generation += 1;
    state_.attached_count = 1;

    last_bounds_ = NormalizeBounds(bounds);
    if (host_)
    {
      host_->SetLiveBrowserBounds(last_bounds_, true);
    }

    const auto frame = browser->GetMainFrame();
    if (frame)
    {
      const auto url = frame->GetURL();
      if (!url.empty())
      {
        state_.url = url.ToString();
      }
    }
    spdlog::info("live.attach completed pane_id={} tab_id={}", pane_id, tab_id);
    return true;
  }

  bool LiveBrowserManager::Detach(std::string *error)
  {
    spdlog::info("live.detach started");
    if (!state_.attached)
    {
      spdlog::info("live.detach skipped: not attached");
      return true;
    }
    ClearAttachment();
    if (host_)
    {
      host_->SetLiveBrowserBounds(last_bounds_, false);
    }
    spdlog::info("live.detach completed");
    return true;
  }

  bool LiveBrowserManager::Navigate(const std::string &url, std::string *error)
  {
    spdlog::info("live.navigate started url={}", url);
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      spdlog::warn("live.navigate failed: not attached");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.navigate failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    browser->GetMainFrame()->LoadURL(url);
    state_.url = url;
    spdlog::info("live.navigate completed url={}", url);
    return true;
  }

  bool LiveBrowserManager::Back(std::string *error)
  {
    spdlog::info("live.back started");
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      spdlog::warn("live.back failed: not attached");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.back failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!browser->CanGoBack())
    {
      if (error)
        *error = "cannot go back";
      spdlog::warn("live.back blocked: cannot go back");
      return false;
    }
    browser->GoBack();
    spdlog::info("live.back completed");
    return true;
  }

  bool LiveBrowserManager::Forward(std::string *error)
  {
    spdlog::info("live.forward started");
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      spdlog::warn("live.forward failed: not attached");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.forward failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!browser->CanGoForward())
    {
      if (error)
        *error = "cannot go forward";
      spdlog::warn("live.forward blocked: cannot go forward");
      return false;
    }
    browser->GoForward();
    spdlog::info("live.forward completed");
    return true;
  }

  bool LiveBrowserManager::Reload(std::string *error)
  {
    spdlog::info("live.reload started");
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      spdlog::warn("live.reload failed: not attached");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.reload failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    browser->Reload();
    spdlog::info("live.reload completed");
    return true;
  }

  bool LiveBrowserManager::Stop(std::string *error)
  {
    spdlog::info("live.stop started");
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      spdlog::warn("live.stop failed: not attached");
      return false;
    }
    CefRefPtr<CefBrowser> browser;
    if (!EnsureBrowser(error, &browser))
    {
      spdlog::warn("live.stop failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    browser->StopLoad();
    spdlog::info("live.stop completed");
    return true;
  }

  bool LiveBrowserManager::SetBounds(const CefRect &bounds, std::string *error)
  {
    if (!state_.attached)
    {
      if (error)
        *error = "live pane is not attached";
      return false;
    }
    last_bounds_ = NormalizeBounds(bounds);
    if (host_)
    {
      host_->SetLiveBrowserBounds(last_bounds_, true);
    }
    return true;
  }

  void LiveBrowserManager::OnAddressChange(const std::string &url)
  {
    state_.url = url;
  }

  void LiveBrowserManager::OnTitleChange(const std::string &title)
  {
    state_.title = title;
  }

  void LiveBrowserManager::OnLoadStateChange(bool is_loading,
                                             bool can_go_back,
                                             bool can_go_forward)
  {
    state_.loading = is_loading;
    state_.can_back = can_go_back;
    state_.can_forward = can_go_forward;
  }

  void LiveBrowserManager::OnBrowserDestroyed()
  {
    ClearAttachment();
  }

  bool LiveBrowserManager::EnsureBrowser(std::string *error, CefRefPtr<CefBrowser> *out)
  {
    if (!host_)
    {
      if (error)
        *error = "live browser host unavailable";
      return false;
    }
    auto browser = host_->GetLiveBrowser();
    if (!browser)
    {
      if (error)
        *error = "live browser not ready";
      return false;
    }
    if (out)
      *out = browser;
    return true;
  }

  void LiveBrowserManager::ClearAttachment()
  {
    state_.attached = false;
    state_.pane_id.clear();
    state_.tab_id.clear();
    state_.can_back = false;
    state_.can_forward = false;
    state_.loading = false;
    state_.attached_count = 0;
  }

} // namespace aw
