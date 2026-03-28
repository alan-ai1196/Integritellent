#include "headless_browser_surface.h"

#include <algorithm>
#include <utility>

namespace aw::shells::headless
{
  namespace
  {
    class HeadlessDevtoolsHost final : public shell_api::IDevtoolsHost
    {
    public:
      explicit HeadlessDevtoolsHost(std::shared_ptr<HeadlessBrowserSurface::State> state)
          : state_(std::move(state))
      {
      }

      void Execute(const std::string &method,
                   const nlohmann::json & /*params*/,
                   ResultCallback callback) override
      {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (method == "Runtime.evaluate")
        {
          callback(true,
                   nlohmann::json{{"result",
                                   {{"value",
                                     {{"x", 0.0},
                                      {"y", state_->scroll_y},
                                      {"h", state_->content_height},
                                      {"vh", state_->viewport_height},
                                      {"t", state_->title}}}}}},
                   "");
          return;
        }
        if (method == "Page.captureScreenshot")
        {
          callback(true, nlohmann::json{{"data", "aGVhZGxlc3MtcG5n"}}, "");
          return;
        }
        if (method == "Page.captureSnapshot")
        {
          callback(true,
                   nlohmann::json{{"data",
                                   "<html><body><h1>Headless Snapshot</h1></body></html>"}},
                   "");
          return;
        }
        if (method == "Accessibility.getFullAXTree")
        {
          callback(true,
                   nlohmann::json{{"nodes",
                                   nlohmann::json::array(
                                       {{{"role", {{"value", "RootWebArea"}}},
                                         {"name", {{"value", state_->title}}},
                                         {"backendDOMNodeId", 1}}})}},
                   "");
          return;
        }
        callback(false, nlohmann::json::object(), "unsupported headless devtools method");
      }

      void Detach() override {}

    private:
      std::shared_ptr<HeadlessBrowserSurface::State> state_;
    };
  } // namespace

  HeadlessBrowserSurface::HeadlessBrowserSurface(int identifier, std::string initial_url)
      : state_(std::make_shared<State>())
  {
    state_->identifier = identifier;
    state_->history = {std::move(initial_url)};
  }

  int HeadlessBrowserSurface::GetIdentifier() const
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->identifier;
  }

  bool HeadlessBrowserSurface::CanGoBack() const
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->history_index > 0;
  }

  bool HeadlessBrowserSurface::CanGoForward() const
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->history_index + 1 < state_->history.size();
  }

  bool HeadlessBrowserSurface::IsLoading() const
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->loading;
  }

  std::string HeadlessBrowserSurface::GetMainUrl() const
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->history[state_->history_index];
  }

  void HeadlessBrowserSurface::LoadUrl(const std::string &url)
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->history_index + 1 < state_->history.size())
    {
      state_->history.resize(state_->history_index + 1);
    }
    state_->history.push_back(url);
    state_->history_index = state_->history.size() - 1;
    state_->title = "Headless: " + url;
    state_->loading = false;
  }

  void HeadlessBrowserSurface::GoBack()
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->history_index > 0)
    {
      --state_->history_index;
    }
  }

  void HeadlessBrowserSurface::GoForward()
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->history_index + 1 < state_->history.size())
    {
      ++state_->history_index;
    }
  }

  void HeadlessBrowserSurface::Reload()
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->loading = false;
  }

  void HeadlessBrowserSurface::StopLoad()
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->loading = false;
  }

  std::shared_ptr<shell_api::IDevtoolsHost> HeadlessBrowserSurface::CreateDevtoolsHost()
  {
    return std::make_shared<HeadlessDevtoolsHost>(state_);
  }

  void HeadlessBrowserSurface::SetTitle(std::string title)
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->title = std::move(title);
  }

  void HeadlessBrowserSurface::SetScrollMetrics(double scroll_y,
                                                double content_height,
                                                double viewport_height)
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->scroll_y = scroll_y;
    state_->content_height = std::max(viewport_height, content_height);
    state_->viewport_height = std::max(1.0, viewport_height);
  }

} // namespace aw::shells::headless
