#include "headless_live_browser_host.h"

namespace aw::shells::headless
{

  std::shared_ptr<shell_api::IBrowserSurface> HeadlessLiveBrowserHost::CreateLiveBrowser(
      const std::string &pane_id,
      const std::string & /*env_id*/,
      const shell_api::Rect &bounds,
      std::string *error)
  {
    if (pane_id.empty())
    {
      if (error)
      {
        *error = "pane_id required";
      }
      return nullptr;
    }
    auto it = panes_.find(pane_id);
    if (it != panes_.end())
    {
      return it->second;
    }
    auto surface = std::make_shared<HeadlessBrowserSurface>(next_id_++);
    panes_[pane_id] = surface;
    pane_by_id_[surface->GetIdentifier()] = pane_id;
    bounds_by_id_[surface->GetIdentifier()] = bounds;
    return surface;
  }

  void HeadlessLiveBrowserHost::CloseLiveBrowser(
      const std::shared_ptr<shell_api::IBrowserSurface> &browser)
  {
    if (!browser)
    {
      return;
    }
    const auto it = pane_by_id_.find(browser->GetIdentifier());
    if (it != pane_by_id_.end())
    {
      focused_pane_id_.clear();
      bounds_by_id_.erase(browser->GetIdentifier());
    }
  }

  void HeadlessLiveBrowserHost::SetLiveBrowserBounds(
      const std::shared_ptr<shell_api::IBrowserSurface> &browser,
      const shell_api::Rect &bounds,
      bool /*visible*/)
  {
    if (!browser)
    {
      return;
    }
    bounds_by_id_[browser->GetIdentifier()] = bounds;
  }

  void HeadlessLiveBrowserHost::FocusLiveBrowser(
      const std::shared_ptr<shell_api::IBrowserSurface> &browser)
  {
    if (!browser)
    {
      return;
    }
    const auto it = pane_by_id_.find(browser->GetIdentifier());
    if (it != pane_by_id_.end())
    {
      focused_pane_id_ = it->second;
    }
  }

} // namespace aw::shells::headless
