#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "shell_api/browser_surface.h"

namespace aw::shells::headless
{

  class HeadlessBrowserSurface final : public shell_api::IBrowserSurface
  {
  public:
    struct State
    {
      int identifier = 0;
      std::vector<std::string> history = {"about:blank"};
      size_t history_index = 0;
      bool loading = false;
      std::string title = "Headless Browser";
      double scroll_y = 0.0;
      double content_height = 1600.0;
      double viewport_height = 900.0;
      mutable std::mutex mutex;
    };

    explicit HeadlessBrowserSurface(int identifier, std::string initial_url = "about:blank");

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

    void SetTitle(std::string title);
    void SetScrollMetrics(double scroll_y, double content_height, double viewport_height);

  private:
    std::shared_ptr<State> state_;
  };

} // namespace aw::shells::headless
