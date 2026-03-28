#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "shell_api/browser_surface.h"
#include "shell_api/devtools_host.h"
#include "shell_api/geometry.h"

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

    virtual std::shared_ptr<shell_api::IBrowserSurface> CreateLiveBrowser(
        const std::string &pane_id,
        const std::string &env_id,
        const shell_api::Rect &bounds,
        std::string *error) = 0;
    virtual void CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) = 0;
    virtual void SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                                      const shell_api::Rect &bounds,
                                      bool visible) = 0;
    virtual void FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) = 0;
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
                const shell_api::Rect &bounds,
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
                   const shell_api::Rect &bounds,
                   bool visible,
                   std::string *error);

    void FocusPane(const std::string &pane_id);
    std::string focused_pane_id() const { return focused_pane_id_; }
    std::shared_ptr<shell_api::IBrowserSurface> GetBrowserSurface(const std::string &pane_id) const;
    std::shared_ptr<shell_api::IDevtoolsHost> GetDevTools(const std::string &pane_id) const;

    void OnAddressChange(const std::string &pane_id, const std::string &url);
    void OnTitleChange(const std::string &pane_id, const std::string &title);
    void OnLoadStateChange(const std::string &pane_id,
                           bool is_loading,
                           bool can_go_back,
                           bool can_go_forward);
    bool OnBrowserDestroyed(const std::string &pane_id, int browser_id = 0);

  private:
    struct LiveBrowserEntry
    {
      LivePaneState state;
      std::shared_ptr<shell_api::IBrowserSurface> browser;
      std::shared_ptr<shell_api::IDevtoolsHost> devtools;
      std::string env_id = "env_default";
      shell_api::Rect last_bounds{0, 0, 1, 1};
      bool close_requested = false;
    };

    LiveBrowserEntry *GetEntry(const std::string &pane_id);
    const LiveBrowserEntry *GetEntry(const std::string &pane_id) const;
    bool EnsureBrowser(const std::string &pane_id,
                       const shell_api::Rect &bounds,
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
