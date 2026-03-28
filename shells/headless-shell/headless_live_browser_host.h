#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "app/live_browser_manager.h"
#include "headless_browser_surface.h"

namespace aw::shells::headless
{

  class HeadlessLiveBrowserHost final : public LiveBrowserHost
  {
  public:
    std::shared_ptr<shell_api::IBrowserSurface> CreateLiveBrowser(const std::string &pane_id,
                                                                  const std::string &env_id,
                                                                  const shell_api::Rect &bounds,
                                                                  std::string *error) override;
    void CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override;
    void SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                              const shell_api::Rect &bounds,
                              bool visible) override;
    void FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override;

    std::string focused_pane_id() const { return focused_pane_id_; }

  private:
    int next_id_ = 1;
    std::unordered_map<std::string, std::shared_ptr<HeadlessBrowserSurface>> panes_;
    std::unordered_map<int, std::string> pane_by_id_;
    std::unordered_map<int, shell_api::Rect> bounds_by_id_;
    std::string focused_pane_id_;
  };

} // namespace aw::shells::headless
