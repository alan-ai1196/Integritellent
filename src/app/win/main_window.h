#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include <windows.h>

#include "app/cef/client_handler.h"
#include "app/operation_manager.h"
#include "bridge/devtools_client.h"
#include "bridge/risk_policy.h"
#include "include/cef_browser.h"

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
    class Snapshotter;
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
  // - Left: UI (app://ui/index.html)
  // - Right: WebPanel (arbitrary URL)
  class MainWindow
  {
  public:
    explicit MainWindow(AppStartupConfig config);
    ~MainWindow();

    MainWindow(const MainWindow &) = delete;
    MainWindow &operator=(const MainWindow &) = delete;

    bool CreateAndShow();

    void LoadUrlInWebPanel(const std::string &url);

    // Called from CEF handlers (UI thread).
    void OnBrowserCreated(BrowserRole role, CefRefPtr<CefBrowser> browser);
    void OnBrowserBeforeClose(BrowserRole role, CefRefPtr<CefBrowser> browser);
    void OnBrowserTitleChange(BrowserRole role, const std::string &title);

    CefRefPtr<CefBrowser> ui_browser() const { return ui_browser_; }
    CefRefPtr<CefBrowser> web_browser() const { return web_browser_; }
    CefRefPtr<bridge::DevToolsClient> web_devtools() const { return web_devtools_; }
    const std::string &web_title() const { return web_title_; }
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

  private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    LRESULT HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

    void CreateBrowsers();
    void ResizeBrowsers();
    void CloseBrowsers();
    void InitWorkspaceServices();

    AppStartupConfig config_;
    HWND hwnd_ = nullptr;
    bool closing_ = false;
    int browser_count_ = 0;

    CefRefPtr<ClientHandler> ui_handler_;
    CefRefPtr<ClientHandler> web_handler_;
    CefRefPtr<CefBrowser> ui_browser_;
    CefRefPtr<CefBrowser> web_browser_;
    CefRefPtr<bridge::DevToolsClient> web_devtools_;
    bridge::RiskPolicy risk_policy_;
    std::string ui_title_;
    std::string web_title_;
    std::optional<std::string> pending_web_url_;
    std::shared_ptr<store::StoreWorker> store_worker_;
    std::unique_ptr<integrations::LogIndexerService> log_indexer_;
    std::unique_ptr<integrations::Snapshotter> snapshotter_;
    aw::app::OperationManager op_manager_;
  };

} // namespace aw
