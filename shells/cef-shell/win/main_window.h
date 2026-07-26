#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <windows.h>

#include "cef-shell/client_handler.h"
#include "cef-shell/offline_cache_manager.h"
#include "cef-shell/snapshotter.h"
#include "app/live_browser_manager.h"
#include "app/operation_manager.h"
#include "bridge/risk_policy.h"
#include "include/cef_browser.h"
#include "include/cef_request_context.h"
#include "shell_api/geometry.h"

namespace aw
{
  namespace store
  {
    class StoreWorker;
  }
  namespace integrations
  {
    class LogIndexerService;
    struct LogIndexerStatus;
  }
  namespace shell_api
  {
    class ITaskRunner;
  }

  struct SplitLayout
  {
    RECT ui{};
    RECT web{};
  };

  SplitLayout ComputeSplitLayout(RECT client_rect, double left_ratio);

  struct AppStartupConfig
  {
    std::filesystem::path repo_root;
    std::filesystem::path ui_dist_dir;
    std::string initial_url;
    double ui_ratio = 0.35; // left pane percentage
  };

  // Owns the Win32 top-level window and two child CEF browsers:
  // - UI (app://ui/index.html), full window
  // - Live WebPanel (arbitrary URL), positioned over UI when attached
  class MainWindow : public LiveBrowserHost
  {
  public:
    explicit MainWindow(AppStartupConfig config);
    ~MainWindow();

    MainWindow(const MainWindow &) = delete;
    MainWindow &operator=(const MainWindow &) = delete;

    bool CreateAndShow();

    void LoadUrlInWebPanel(const std::string &url);
    void EnqueueExternalOpenUrl(const std::string &url);
    void EnqueueExternalActivate();

    // Called from CEF handlers (UI thread).
    void OnBrowserCreated(BrowserRole role,
                          CefRefPtr<CefBrowser> browser,
                          const std::string &pane_id);
    void OnBrowserBeforeClose(BrowserRole role,
                              CefRefPtr<CefBrowser> browser,
                              const std::string &pane_id);
    void OnBrowserTitleChange(BrowserRole role,
                              const std::string &title,
                              const std::string &pane_id);
    void OnBrowserAddressChange(BrowserRole role,
                                const std::string &url,
                                const std::string &pane_id);
    void OnBrowserLoadStateChange(BrowserRole role,
                                  bool is_loading,
                                  bool can_go_back,
                                  bool can_go_forward,
                                  const std::string &pane_id);
    void OnPopupRequested(const std::string &opener_pane_id,
                          const std::string &target_url,
                          const std::string &disposition,
                          bool user_gesture);
    void OnLinkClickRequested(const std::string &opener_pane_id,
                              const std::string &target_url,
                              const std::string &anchor_text,
                              const std::string &source);
    void InjectLinkCaptureScript(CefRefPtr<CefBrowser> browser,
                                 const std::string &pane_id);

    LiveBrowserManager *live_manager() const { return live_manager_.get(); }
    aw::app::OfflineCacheManager *offline_cache_manager() const
    {
      return offline_cache_manager_.get();
    }

    // LiveBrowserHost
    std::shared_ptr<shell_api::IBrowserSurface> CreateLiveBrowser(const std::string &pane_id,
                                                                  const std::string &env_id,
                                                                  const shell_api::Rect &bounds,
                                                                  std::string *error) override;
    void CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override;
    void SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                              const shell_api::Rect &bounds,
                              bool visible) override;
    void FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override;

    HWND hwnd() const { return hwnd_; }
    CefRefPtr<CefBrowser> ui_browser() const { return ui_browser_; }
    bridge::RiskPolicy &risk_policy() { return risk_policy_; }
    std::shared_ptr<store::StoreWorker> store_worker() const { return store_worker_; }
    aw::app::OperationManager &op_manager() { return op_manager_; }
    const aw::app::OperationManager &op_manager() const { return op_manager_; }

    const AppStartupConfig &config() const { return config_; }
    void StopStoreWorker();
    void RestartStoreWorker();
    void PrimeLogIndexStateToEnd();
    void RequestLogReindex(bool from_beginning);
    bool GetLogIndexerStatus(aw::integrations::LogIndexerStatus *out) const;
    void RequestClose();

  private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    LRESULT HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

    void CreateBrowsers();
    void ResizeBrowsers();
    void RequestAppClose();
    void RequestAllBrowsersClose();
    void FinalizeHostWindowClose();
    void MaybeQuitMessageLoop();
    bool TryStartExitCache();
    void InitWorkspaceServices();
    void ProcessExternalCommands();
    void DispatchExternalOpenUrl(const std::string &url);
    void SendUiEvent(const std::string &event_name, const std::string &payload_json);
    void NotifyLiveStateChanged(const std::string &pane_id, bool removed = false);
    void PersistExternalOpenUrl(const std::string &url);
    void ActivateWindow();
    CefRefPtr<CefRequestContext> GetOrCreateEnvRequestContext(const std::string &env_id);

    enum class ExternalCommandKind
    {
      kActivate,
      kOpenUrl
    };

    struct ExternalCommand
    {
      ExternalCommandKind kind = ExternalCommandKind::kActivate;
      std::string url;
      bool persisted = false;
    };

    enum class CloseState
    {
      kRunning,
      kWaitingForBrowserClose,
      kHostWindowClosing,
      kHostWindowDestroyed,
      kMessageLoopQuit,
    };

    struct BrowserEntry
    {
      BrowserRole role = BrowserRole::kUi;
      std::string pane_id;
    };

    static constexpr UINT kMsgExternalCommand = WM_APP + 41;

    AppStartupConfig config_;
    // Written on the UI thread (WndProc), read from the single-instance pipe
    // thread in Enqueue* — atomic keeps that cross-thread read defined.
    std::atomic<HWND> hwnd_{nullptr};
    CloseState close_state_ = CloseState::kRunning;
    bool host_window_destroyed_ = false;
    std::unordered_map<int, BrowserEntry> browser_entries_;

    CefRefPtr<ClientHandler> ui_handler_;
    CefRefPtr<CefBrowser> ui_browser_;
    bridge::RiskPolicy risk_policy_;
    std::string ui_title_;
    bool ui_ready_ = false;
    std::mutex external_mu_;
    std::vector<ExternalCommand> external_commands_;
    std::unique_ptr<LiveBrowserManager> live_manager_;
    std::unique_ptr<aw::app::OfflineCacheManager> offline_cache_manager_;
    bool exit_cache_pending_ = false;
    std::unordered_map<std::string, CefRefPtr<ClientHandler>> live_handlers_;
    std::unordered_map<int, std::string> live_browser_id_to_pane_;
    std::unordered_map<std::string, int> live_active_browser_id_by_pane_;
    std::unordered_map<std::string, CefRefPtr<CefRequestContext>> env_request_contexts_;
    std::shared_ptr<store::StoreWorker> store_worker_;
    std::shared_ptr<shell_api::ITaskRunner> task_runner_;
    std::unique_ptr<integrations::LogIndexerService> log_indexer_;
    std::unique_ptr<integrations::Snapshotter> snapshotter_;
    aw::app::OperationManager op_manager_;
  };

} // namespace aw
