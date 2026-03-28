#include "app/live_browser_manager.h"

#include <algorithm>

#include "spdlog/spdlog.h"

namespace aw
{
  namespace
  {
    shell_api::Rect NormalizeBounds(const shell_api::Rect &bounds)
    {
      return shell_api::Rect{
          bounds.x,
          bounds.y,
          std::max(1, bounds.width),
          std::max(1, bounds.height),
      };
    }
  } // namespace

  LiveBrowserManager::LiveBrowserManager(LiveBrowserHost *host) : host_(host) {}

  LiveBrowserManager::LiveBrowserEntry *LiveBrowserManager::GetEntry(const std::string &pane_id)
  {
    auto it = entries_.find(pane_id);
    return it == entries_.end() ? nullptr : &it->second;
  }

  const LiveBrowserManager::LiveBrowserEntry *LiveBrowserManager::GetEntry(
      const std::string &pane_id) const
  {
    auto it = entries_.find(pane_id);
    return it == entries_.end() ? nullptr : &it->second;
  }

  int LiveBrowserManager::AttachedCount() const
  {
    int count = 0;
    for (const auto &entry : entries_)
    {
      if (entry.second.state.attached)
      {
        ++count;
      }
    }
    return count;
  }

  void LiveBrowserManager::UpdateStateFromBrowser(LiveBrowserEntry &entry)
  {
    if (!entry.browser)
    {
      return;
    }
    entry.state.can_back = entry.browser->CanGoBack();
    entry.state.can_forward = entry.browser->CanGoForward();
    entry.state.loading = entry.browser->IsLoading();
    const auto url = entry.browser->GetMainUrl();
    if (!url.empty())
    {
      entry.state.url = url;
    }
  }

  std::vector<LivePaneState> LiveBrowserManager::GetStates()
  {
    std::vector<LivePaneState> states;
    const int attached_count = AttachedCount();
    states.reserve(entries_.size());
    for (auto &entry : entries_)
    {
      UpdateStateFromBrowser(entry.second);
      entry.second.state.attached_count = attached_count;
      states.push_back(entry.second.state);
    }
    return states;
  }

  std::optional<LivePaneState> LiveBrowserManager::GetState(const std::string &pane_id)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      return std::nullopt;
    }
    UpdateStateFromBrowser(*entry);
    entry->state.attached_count = AttachedCount();
    return entry->state;
  }

  bool LiveBrowserManager::EnsureBrowser(const std::string &pane_id,
                                         const shell_api::Rect &bounds,
                                         std::string *error,
                                         LiveBrowserEntry **out)
  {
    if (!host_)
    {
      if (error)
      {
        *error = "live browser host unavailable";
      }
      return false;
    }

    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      if (error)
      {
        *error = "live pane not tracked";
      }
      return false;
    }

    if (!entry->browser)
    {
      const auto normalized = NormalizeBounds(bounds);
      auto browser = host_->CreateLiveBrowser(pane_id, entry->env_id, normalized, error);
      if (!browser)
      {
        if (error && error->empty())
        {
          *error = "live browser not ready";
        }
        return false;
      }
      entry->browser = std::move(browser);
      entry->devtools = entry->browser->CreateDevtoolsHost();
      entry->last_bounds = normalized;
    }

    if (out)
    {
      *out = entry;
    }
    return true;
  }

  bool LiveBrowserManager::Attach(const std::string &pane_id,
                                  const std::string &tab_id,
                                  const std::string &env_id,
                                  const shell_api::Rect &bounds,
                                  std::string *error)
  {
    spdlog::info("live.attach started pane_id={} tab_id={}", pane_id, tab_id);
    if (pane_id.empty() || tab_id.empty())
    {
      if (error)
      {
        *error = "attach requires pane_id and tab_id";
      }
      spdlog::warn("live.attach failed: missing pane_id/tab_id");
      return false;
    }

    const bool existed = entries_.find(pane_id) != entries_.end();
    auto &entry = entries_[pane_id];
    if (entry.close_requested && entry.browser)
    {
      if (error)
      {
        *error = "live pane is closing";
      }
      spdlog::warn("live.attach failed: pane closing pane_id={}", pane_id);
      return false;
    }
    entry.state.attached = true;
    entry.state.pane_id = pane_id;
    entry.state.tab_id = tab_id;
    entry.state.attach_generation += 1;
    entry.env_id = env_id.empty() ? "env_default" : env_id;
    entry.close_requested = false;

    LiveBrowserEntry *entry_ptr = nullptr;
    if (!EnsureBrowser(pane_id, bounds, error, &entry_ptr))
    {
      spdlog::warn("live.attach failed: {}", error ? *error : "browser unavailable");
      if (!existed)
      {
        entries_.erase(pane_id);
      }
      return false;
    }

    const auto normalized = NormalizeBounds(bounds);
    entry_ptr->last_bounds = normalized;
    if (host_)
    {
      host_->SetLiveBrowserBounds(entry_ptr->browser, normalized, true);
    }

    UpdateStateFromBrowser(*entry_ptr);
    entry_ptr->state.attached_count = AttachedCount();

    if (focused_pane_id_.empty())
    {
      focused_pane_id_ = pane_id;
    }

    spdlog::info("live.attach completed pane_id={} tab_id={}", pane_id, tab_id);
    return true;
  }

  bool LiveBrowserManager::Detach(const std::string &pane_id, std::string *error)
  {
    spdlog::info("live.detach started pane_id={}", pane_id);
    if (pane_id.empty())
    {
      if (error)
      {
        *error = "detach requires pane_id";
      }
      return false;
    }

    auto it = entries_.find(pane_id);
    if (it == entries_.end())
    {
      spdlog::info("live.detach skipped: not attached");
      return true;
    }

    auto browser = it->second.browser;
    const auto bounds = it->second.last_bounds;
    if (it->second.devtools)
    {
      it->second.devtools->Detach();
    }
    it->second.state.attached = false;
    it->second.close_requested = true;
    if (host_ && browser)
    {
      host_->SetLiveBrowserBounds(browser, bounds, false);
      host_->CloseLiveBrowser(browser);
    }
    if (!browser)
    {
      entries_.erase(it);
    }

    if (focused_pane_id_ == pane_id)
    {
      focused_pane_id_.clear();
      for (const auto &entry : entries_)
      {
        if (entry.second.state.attached)
        {
          focused_pane_id_ = entry.first;
          break;
        }
      }
    }
    spdlog::info("live.detach completed pane_id={}", pane_id);
    return true;
  }

  void LiveBrowserManager::DetachAll()
  {
    for (auto it = entries_.begin(); it != entries_.end();)
    {
      auto &entry = it->second;
      entry.state.attached = false;
      entry.close_requested = true;
      if (entry.devtools)
      {
        entry.devtools->Detach();
      }
      if (host_ && entry.browser)
      {
        host_->SetLiveBrowserBounds(entry.browser, entry.last_bounds, false);
        host_->CloseLiveBrowser(entry.browser);
        ++it;
        continue;
      }
      it = entries_.erase(it);
    }
    focused_pane_id_.clear();
  }

  void LiveBrowserManager::DetachByTab(const std::string &tab_id)
  {
    if (tab_id.empty())
    {
      return;
    }
    std::vector<std::string> pane_ids;
    for (const auto &entry : entries_)
    {
      if (entry.second.state.tab_id == tab_id)
      {
        pane_ids.push_back(entry.first);
      }
    }
    for (const auto &pane_id : pane_ids)
    {
      std::string err;
      Detach(pane_id, &err);
    }
  }

  bool LiveBrowserManager::Navigate(const std::string &pane_id,
                                    const std::string &url,
                                    std::string *error)
  {
    spdlog::info("live.navigate started pane_id={} url={}", pane_id, url);
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      spdlog::warn("live.navigate failed: not attached");
      return false;
    }
    if (!EnsureBrowser(pane_id, entry->last_bounds, error, &entry))
    {
      spdlog::warn("live.navigate failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!entry->browser)
    {
      if (error)
      {
        *error = "live browser not ready";
      }
      return false;
    }
    entry->browser->LoadUrl(url);
    entry->state.url = url;
    spdlog::info("live.navigate completed pane_id={} url={}", pane_id, url);
    return true;
  }

  bool LiveBrowserManager::Back(const std::string &pane_id, std::string *error)
  {
    spdlog::info("live.back started pane_id={}", pane_id);
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      spdlog::warn("live.back failed: not attached");
      return false;
    }
    if (!EnsureBrowser(pane_id, entry->last_bounds, error, &entry))
    {
      spdlog::warn("live.back failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!entry->browser)
    {
      if (error)
      {
        *error = "live browser not ready";
      }
      return false;
    }
    if (!entry->browser->CanGoBack())
    {
      if (error)
      {
        *error = "cannot go back";
      }
      spdlog::warn("live.back blocked: cannot go back");
      return false;
    }
    entry->browser->GoBack();
    spdlog::info("live.back completed pane_id={}", pane_id);
    return true;
  }

  bool LiveBrowserManager::Forward(const std::string &pane_id, std::string *error)
  {
    spdlog::info("live.forward started pane_id={}", pane_id);
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      spdlog::warn("live.forward failed: not attached");
      return false;
    }
    if (!EnsureBrowser(pane_id, entry->last_bounds, error, &entry))
    {
      spdlog::warn("live.forward failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!entry->browser)
    {
      if (error)
      {
        *error = "live browser not ready";
      }
      return false;
    }
    if (!entry->browser->CanGoForward())
    {
      if (error)
      {
        *error = "cannot go forward";
      }
      spdlog::warn("live.forward blocked: cannot go forward");
      return false;
    }
    entry->browser->GoForward();
    spdlog::info("live.forward completed pane_id={}", pane_id);
    return true;
  }

  bool LiveBrowserManager::Reload(const std::string &pane_id, std::string *error)
  {
    spdlog::info("live.reload started pane_id={}", pane_id);
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      spdlog::warn("live.reload failed: not attached");
      return false;
    }
    if (!EnsureBrowser(pane_id, entry->last_bounds, error, &entry))
    {
      spdlog::warn("live.reload failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!entry->browser)
    {
      if (error)
      {
        *error = "live browser not ready";
      }
      return false;
    }
    entry->browser->Reload();
    spdlog::info("live.reload completed pane_id={}", pane_id);
    return true;
  }

  bool LiveBrowserManager::Stop(const std::string &pane_id, std::string *error)
  {
    spdlog::info("live.stop started pane_id={}", pane_id);
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      spdlog::warn("live.stop failed: not attached");
      return false;
    }
    if (!EnsureBrowser(pane_id, entry->last_bounds, error, &entry))
    {
      spdlog::warn("live.stop failed: {}", error ? *error : "browser unavailable");
      return false;
    }
    if (!entry->browser)
    {
      if (error)
      {
        *error = "live browser not ready";
      }
      return false;
    }
    entry->browser->StopLoad();
    spdlog::info("live.stop completed pane_id={}", pane_id);
    return true;
  }

  bool LiveBrowserManager::SetBounds(const std::string &pane_id,
                                     const shell_api::Rect &bounds,
                                     bool visible,
                                     std::string *error)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      if (error)
      {
        *error = "live pane is not attached";
      }
      return false;
    }
    const auto normalized = NormalizeBounds(bounds);
    entry->last_bounds = normalized;
    if (host_ && entry->browser)
    {
      host_->SetLiveBrowserBounds(entry->browser, normalized, visible);
    }
    return true;
  }

  void LiveBrowserManager::FocusPane(const std::string &pane_id)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry || !entry->state.attached)
    {
      return;
    }
    focused_pane_id_ = pane_id;
    if (host_ && entry->browser)
    {
      host_->FocusLiveBrowser(entry->browser);
    }
  }

  std::shared_ptr<shell_api::IBrowserSurface> LiveBrowserManager::GetBrowserSurface(
      const std::string &pane_id) const
  {
    const auto *entry = GetEntry(pane_id);
    return entry ? entry->browser : std::shared_ptr<shell_api::IBrowserSurface>();
  }

  std::shared_ptr<shell_api::IDevtoolsHost> LiveBrowserManager::GetDevTools(
      const std::string &pane_id) const
  {
    const auto *entry = GetEntry(pane_id);
    return entry ? entry->devtools : std::shared_ptr<shell_api::IDevtoolsHost>();
  }

  void LiveBrowserManager::OnAddressChange(const std::string &pane_id, const std::string &url)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      return;
    }
    entry->state.url = url;
  }

  void LiveBrowserManager::OnTitleChange(const std::string &pane_id, const std::string &title)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      return;
    }
    entry->state.title = title;
  }

  void LiveBrowserManager::OnLoadStateChange(const std::string &pane_id,
                                             bool is_loading,
                                             bool can_go_back,
                                             bool can_go_forward)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      return;
    }
    entry->state.loading = is_loading;
    entry->state.can_back = can_go_back;
    entry->state.can_forward = can_go_forward;
  }

  bool LiveBrowserManager::OnBrowserDestroyed(const std::string &pane_id, int browser_id)
  {
    auto *entry = GetEntry(pane_id);
    if (!entry)
    {
      return false;
    }

    if (browser_id > 0 && entry->browser &&
        entry->browser->GetIdentifier() != browser_id)
    {
      spdlog::warn("live.browser_destroyed ignored stale callback pane_id={} closing_browser={} active_browser={}",
                   pane_id,
                   browser_id,
                   entry->browser->GetIdentifier());
      return false;
    }

    RemoveEntry(pane_id);
    return true;
  }

  void LiveBrowserManager::RemoveEntry(const std::string &pane_id)
  {
    auto it = entries_.find(pane_id);
    if (it == entries_.end())
    {
      return;
    }
    if (it->second.devtools)
    {
      it->second.devtools->Detach();
    }
    entries_.erase(it);
    if (focused_pane_id_ == pane_id)
    {
      focused_pane_id_ = entries_.empty() ? "" : entries_.begin()->first;
    }
  }

} // namespace aw
