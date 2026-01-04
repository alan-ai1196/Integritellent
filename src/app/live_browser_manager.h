#pragma once

#include <string>

#include "include/cef_browser.h"

namespace aw
{

  struct LivePaneState
  {
    bool attached = false;
    std::string pane_id;
    std::string tab_id;
    std::string url;
    std::string title;
    bool can_back = false;
    bool can_forward = false;
    bool loading = false;
    int attached_count = 0;
    int attach_generation = 0;
  };

  class LiveBrowserHost
  {
  public:
    virtual ~LiveBrowserHost() = default;
    virtual CefRefPtr<CefBrowser> GetLiveBrowser() const = 0;
    virtual void SetLiveBrowserBounds(const CefRect &bounds, bool visible) = 0;
  };

  class LiveBrowserManager
  {
  public:
    explicit LiveBrowserManager(LiveBrowserHost *host);

    LivePaneState GetState();
    bool Attach(const std::string &pane_id,
                const std::string &tab_id,
                const CefRect &bounds,
                std::string *error);
    bool Detach(std::string *error);
    bool Navigate(const std::string &url, std::string *error);
    bool Back(std::string *error);
    bool Forward(std::string *error);
    bool Reload(std::string *error);
    bool Stop(std::string *error);
    bool SetBounds(const CefRect &bounds, std::string *error);

    void OnAddressChange(const std::string &url);
    void OnTitleChange(const std::string &title);
    void OnLoadStateChange(bool is_loading, bool can_go_back, bool can_go_forward);
    void OnBrowserDestroyed();

    bool attached() const { return state_.attached; }
    const std::string &attached_pane_id() const { return state_.pane_id; }
    const std::string &attached_tab_id() const { return state_.tab_id; }

  private:
    bool EnsureBrowser(std::string *error, CefRefPtr<CefBrowser> *out);
    void ClearAttachment();

    LiveBrowserHost *host_ = nullptr;
    LivePaneState state_;
    CefRect last_bounds_{0, 0, 1, 1};
  };

} // namespace aw
