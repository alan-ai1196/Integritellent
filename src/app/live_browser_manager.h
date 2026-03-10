#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "include/cef_browser.h"
#include "bridge/devtools_client.h"

namespace aw
{
  namespace bridge
  {
    class DevToolsClient;
  }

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
    virtual CefRefPtr<CefBrowser> CreateLiveBrowser(const std::string &pane_id,
                                                    const std::string &env_id,
                                                    const CefRect &bounds,
                                                    std::string *error) = 0;
    virtual void CloseLiveBrowser(CefRefPtr<CefBrowser> browser) = 0;
    virtual void SetLiveBrowserBounds(CefRefPtr<CefBrowser> browser,
                                      const CefRect &bounds,
                                      bool visible) = 0;
    virtual void FocusLiveBrowser(CefRefPtr<CefBrowser> browser) = 0;
  };

  class LiveBrowserManager
  {
  public:
    explicit LiveBrowserManager(LiveBrowserHost *host);

    std::vector<LivePaneState> GetStates();
    std::optional<LivePaneState> GetState(const std::string &pane_id);
    bool Attach(const std::string &pane_id,
                const std::string &tab_id,
                const std::string &env_id,
                const CefRect &bounds,
                std::string *error);
    bool Detach(const std::string &pane_id, std::string *error);
    void DetachAll();
    void DetachByTab(const std::string &tab_id);
    bool Navigate(const std::string &pane_id, const std::string &url, std::string *error);
    bool Back(const std::string &pane_id, std::string *error);
    bool Forward(const std::string &pane_id, std::string *error);
    bool Reload(const std::string &pane_id, std::string *error);
    bool Stop(const std::string &pane_id, std::string *error);
    bool SetBounds(const std::string &pane_id,
                   const CefRect &bounds,
                   bool visible,
                   std::string *error);

    void FocusPane(const std::string &pane_id);
    std::string focused_pane_id() const { return focused_pane_id_; }
    CefRefPtr<CefBrowser> GetBrowser(const std::string &pane_id) const;
    CefRefPtr<bridge::DevToolsClient> GetDevTools(const std::string &pane_id) const;

    void OnAddressChange(const std::string &pane_id, const std::string &url);
    void OnTitleChange(const std::string &pane_id, const std::string &title);
    void OnLoadStateChange(const std::string &pane_id,
                           bool is_loading,
                           bool can_go_back,
                           bool can_go_forward);
    bool OnBrowserDestroyed(const std::string &pane_id,
                            CefRefPtr<CefBrowser> browser = nullptr);

  private:
    struct LiveBrowserEntry
    {
      LivePaneState state;
      CefRefPtr<CefBrowser> browser;
      CefRefPtr<bridge::DevToolsClient> devtools;
      std::string env_id = "env_default";
      CefRect last_bounds{0, 0, 1, 1};
      bool close_requested = false;
    };

    LiveBrowserEntry *GetEntry(const std::string &pane_id);
    const LiveBrowserEntry *GetEntry(const std::string &pane_id) const;
    bool EnsureBrowser(const std::string &pane_id,
                       const CefRect &bounds,
                       std::string *error,
                       LiveBrowserEntry **out);
    void UpdateStateFromBrowser(LiveBrowserEntry &entry);
    void RemoveEntry(const std::string &pane_id);
    int AttachedCount() const;

    LiveBrowserHost *host_ = nullptr;
    std::unordered_map<std::string, LiveBrowserEntry> entries_;
    std::string focused_pane_id_;
  };

} // namespace aw
