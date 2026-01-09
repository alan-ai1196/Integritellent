#include "app/win/main_window.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "app/cef/ipc_router.h"
#include "app/cef/scheme_handler.h"
#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_task.h"
#include "include/cef_request_context.h"
#include "integrations/log_indexer_service.h"
#include "integrations/snapshotter.h"
#include "integrations/workspace_snapshot.h"
#include "nlohmann/json.hpp"
#include "spdlog/spdlog.h"
#include "store/dtos.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

    const wchar_t kWindowClassName[] = L"IntegritellentMainWindow";

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t c : u8)
      {
        out.push_back(static_cast<char>(c));
      }
      return out;
    }

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

    void PostDelayedToUi(int delay_ms, std::function<void()> fn)
    {
      CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
    }

  } // namespace

  MainWindow::MainWindow(AppStartupConfig config) : config_(std::move(config))
  {
    // MVP defaults: allow automation on local demo-site only.
    risk_policy_.origin_allowlist = {"http://localhost:5174", "http://127.0.0.1:5174"};
    risk_policy_.origin_denylist = {
        "https://pay.google.com",
        "https://www.paypal.com",
        "https://checkout.stripe.com",
    };
    InitWorkspaceServices();
    live_manager_ = std::make_unique<LiveBrowserManager>(this);
  }

  MainWindow::~MainWindow() { StopStoreWorker(); }

  void MainWindow::InitWorkspaceServices()
  {
    store_worker_ = std::make_shared<store::StoreWorker>(store::StoreDbConfig{});
    offline_cache_manager_ =
        std::make_unique<aw::app::OfflineCacheManager>(this, store_worker_);
    const auto log_path = util::GetActionsLogPath();
    {
      std::string err;
      if (!util::EnsureActionsLogExists(log_path, &err))
      {
        spdlog::warn("ACTIONS_LOG_BOOTSTRAP_FAILED path={} error={}",
                     log_path.string(), err);
      }
    }
    snapshotter_ = std::make_unique<integrations::Snapshotter>(store_worker_, this);
    log_indexer_ = std::make_unique<integrations::LogIndexerService>(
        store_worker_, log_path, "ui", snapshotter_.get());
    log_indexer_->Start();

    store_worker_->Post([](store::StoreApi &api)
                        {
      int deleted = 0;
      std::string err;
      if (!integrations::EnforceAutoSnapshotRetention(
              api, integrations::kWorkspaceRootBlockId,
              integrations::kAutoSnapshotRetentionMax, &deleted, &err)) {
        if (!err.empty()) {
          spdlog::warn("Snapshot retention cleanup failed: {}", err);
        }
        return;
      }
      if (deleted > 0) {
        spdlog::info("Snapshot retention cleanup deleted {} auto snapshots", deleted);
      } });
  }

  void MainWindow::StopStoreWorker()
  {
    if (log_indexer_)
    {
      log_indexer_->Stop();
      log_indexer_.reset();
    }
    if (snapshotter_)
    {
      snapshotter_.reset();
    }
    if (offline_cache_manager_)
    {
      offline_cache_manager_.reset();
    }
    if (!store_worker_)
    {
      return;
    }
    store_worker_->StopAndJoin();
    store_worker_.reset();
  }

  void MainWindow::RestartStoreWorker()
  {
    StopStoreWorker();
    InitWorkspaceServices();
  }

  void MainWindow::PrimeLogIndexStateToEnd()
  {
    if (!store_worker_)
    {
      return;
    }
    const auto log_path = util::GetActionsLogPath();
    std::error_code ec;
    int64_t last_offset = 0;
    if (std::filesystem::exists(log_path, ec))
    {
      const auto size = std::filesystem::file_size(log_path, ec);
      if (!ec)
      {
        last_offset = static_cast<int64_t>(size);
      }
    }
    const std::string path_utf8 = PathToUtf8(log_path);
    store_worker_->Post([path_utf8, last_offset](store::StoreApi &api)
                        {
      store::LogIndexStateRow state;
      state.source = "ui";
      state.file_path = path_utf8;
      state.last_offset = last_offset;
      state.updated_at_ms = NowUnixMs();
      std::string err;
      if (!api.UpsertLogIndexState(state, &err) && !err.empty())
      {
        spdlog::warn("Log index state prime failed: {}", err);
      } });
  }

  void MainWindow::RequestLogReindex(bool from_beginning)
  {
    if (!log_indexer_)
    {
      return;
    }
    log_indexer_->RequestReindex(from_beginning);
  }

  bool MainWindow::GetLogIndexerStatus(aw::integrations::LogIndexerStatus *out) const
  {
    if (!out)
    {
      return false;
    }
    if (!log_indexer_)
    {
      return false;
    }
    *out = log_indexer_->GetStatus();
    return true;
  }

  void MainWindow::RequestClose()
  {
    exit_cache_pending_ = false;
    CloseBrowsers();
  }

  bool MainWindow::CreateAndShow()
  {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kWindowClassName, L"Integritellent (MVP)",
                            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1400,
                            900, nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_)
    {
      return false;
    }

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
  }

  void MainWindow::LoadUrlInWebPanel(const std::string &url)
  {
    spdlog::info("openUrl -> {}", url);
    if (web_browser_)
    {
      web_browser_->GetMainFrame()->LoadURL(url);
      return;
    }
    pending_web_url_ = url;
  }

  void MainWindow::EnqueueExternalOpenUrl(const std::string &url)
  {
    if (url.empty())
    {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(external_mu_);
      external_commands_.push_back({ExternalCommandKind::kOpenUrl, url});
    }
    if (hwnd_)
    {
      PostMessage(hwnd_, kMsgExternalCommand, 0, 0);
    }
    spdlog::info("SingleInstance received open-url url={}", url);
  }

  void MainWindow::EnqueueExternalActivate()
  {
    {
      std::lock_guard<std::mutex> lock(external_mu_);
      external_commands_.push_back({ExternalCommandKind::kActivate, {}});
    }
    if (hwnd_)
    {
      PostMessage(hwnd_, kMsgExternalCommand, 0, 0);
    }
    spdlog::info("SingleInstance received activate");
  }

  void MainWindow::OnBrowserCreated(BrowserRole role, CefRefPtr<CefBrowser> browser)
  {
    browser_count_++;
    if (role == BrowserRole::kUi)
    {
      ui_browser_ = browser;
      ProcessExternalCommands();
    }
    else
    {
      web_browser_ = browser;
      web_devtools_ = new bridge::DevToolsClient(web_browser_);
      if (pending_web_url_)
      {
        web_browser_->GetMainFrame()->LoadURL(*pending_web_url_);
        pending_web_url_.reset();
      }
      ApplyWebPanelBounds();
    }
    ResizeBrowsers();
  }

  void MainWindow::OnBrowserBeforeClose(BrowserRole role, CefRefPtr<CefBrowser> /*browser*/)
  {
    if (role == BrowserRole::kUi)
    {
      ui_browser_ = nullptr;
      ui_title_.clear();
      ui_ready_ = false;
    }
    else
    {
      web_browser_ = nullptr;
      web_devtools_ = nullptr;
      web_title_.clear();
      if (live_manager_)
      {
        live_manager_->OnBrowserDestroyed();
      }
    }

    browser_count_--;
    if (browser_count_ <= 0)
    {
      hwnd_ = nullptr;
      CefQuitMessageLoop();
    }
  }

  void MainWindow::OnBrowserTitleChange(BrowserRole role, const std::string &title)
  {
    if (role == BrowserRole::kUi)
    {
      ui_title_ = title;
    }
    else
    {
      web_title_ = title;
      if (live_manager_)
      {
        live_manager_->OnTitleChange(title);
      }
    }
  }

  void MainWindow::OnBrowserAddressChange(BrowserRole role, const std::string &url)
  {
    if (role != BrowserRole::kWeb)
    {
      return;
    }
    if (live_manager_)
    {
      live_manager_->OnAddressChange(url);
    }
  }

  void MainWindow::OnBrowserLoadStateChange(BrowserRole role,
                                            bool is_loading,
                                            bool can_go_back,
                                            bool can_go_forward)
  {
    if (role == BrowserRole::kUi)
    {
      if (!is_loading && !ui_ready_)
      {
        ui_ready_ = true;
        ProcessExternalCommands();
      }
      return;
    }
    if (role != BrowserRole::kWeb)
    {
      return;
    }
    if (live_manager_)
    {
      live_manager_->OnLoadStateChange(is_loading, can_go_back, can_go_forward);
    }
  }

  void MainWindow::SetLiveBrowserBounds(const CefRect &bounds, bool visible)
  {
    live_bounds_ = bounds;
    live_visible_ = visible;
    ApplyWebPanelBounds();
  }

  LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
  {
    if (msg == WM_NCCREATE)
    {
      auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
      auto *self = reinterpret_cast<MainWindow *>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hwnd;
    }

    auto *self = reinterpret_cast<MainWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self)
    {
      return self->HandleMessage(msg, wparam, lparam);
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }

  LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam)
  {
    switch (msg)
    {
    case WM_CREATE:
    {
      CreateBrowsers();
      return 0;
    }
    case WM_SIZE:
    {
      ResizeBrowsers();
      return 0;
    }
    case WM_SETFOCUS:
    {
      const bool live_attached = live_manager_ && live_manager_->attached();
      if (live_attached && web_browser_)
      {
        ::SetFocus(web_browser_->GetHost()->GetWindowHandle());
      }
      else if (ui_browser_)
      {
        ::SetFocus(ui_browser_->GetHost()->GetWindowHandle());
      }
      return 0;
    }
    case WM_CLOSE:
    {
      if (TryStartExitCache())
      {
        return 0;
      }
      CloseBrowsers();
      return 0;
    }
    case WM_DESTROY:
    {
      PostQuitMessage(0);
      return 0;
    }
    case kMsgExternalCommand:
    {
      ProcessExternalCommands();
      return 0;
    }
    default:
      return DefWindowProcW(hwnd_, msg, wparam, lparam);
    }
  }

  void MainWindow::ProcessExternalCommands()
  {
    std::vector<ExternalCommand> commands;
    {
      std::lock_guard<std::mutex> lock(external_mu_);
      if (external_commands_.empty())
      {
        return;
      }
      commands.swap(external_commands_);
    }

    const bool ui_can_dispatch = ui_browser_ && ui_ready_;
    std::vector<ExternalCommand> deferred;
    for (const auto &cmd : commands)
    {
      if (cmd.kind == ExternalCommandKind::kActivate)
      {
        ActivateWindow();
        continue;
      }
      ActivateWindow();
      ExternalCommand next = cmd;
      if (!next.persisted)
      {
        PersistExternalOpenUrl(next.url);
        next.persisted = true;
      }
      if (!ui_can_dispatch)
      {
        deferred.push_back(next);
        continue;
      }
      DispatchExternalOpenUrl(cmd.url);
    }

    if (!deferred.empty())
    {
      std::lock_guard<std::mutex> lock(external_mu_);
      external_commands_.insert(external_commands_.begin(),
                                deferred.begin(), deferred.end());
    }
  }

  void MainWindow::DispatchExternalOpenUrl(const std::string &url)
  {
    if (!ui_browser_ || url.empty())
    {
      return;
    }
    nlohmann::json payload;
    payload["url"] = url;
    const std::string detail = payload.dump();
    const std::string script =
        "(function(){ window.__externalOpenUrlQueue = window.__externalOpenUrlQueue || []; "
        "window.__externalOpenUrlQueue.push(" +
        detail +
        "); window.dispatchEvent(new CustomEvent('external-open-url', { detail: " +
        detail + " })); })();";
    ui_browser_->GetMainFrame()->ExecuteJavaScript(script, "app://ui/index.html", 0);
  }

  void MainWindow::PersistExternalOpenUrl(const std::string &url)
  {
    if (url.empty())
    {
      return;
    }
    auto worker = store_worker_;
    if (!worker)
    {
      return;
    }
    worker->Post([url](store::StoreApi &api)
                 {
      std::string err;
      std::vector<store::WorkspaceRow> workspaces;
      if (!api.ListWorkspaces(&workspaces, &err))
      {
        spdlog::warn("SingleInstance persist: ListWorkspaces failed: {}",
                     err.empty() ? "unknown" : err);
        return;
      }

      store::WorkspaceRow workspace;
      if (workspaces.empty())
      {
        if (!api.CreateWorkspace("New workspace", std::nullopt, std::nullopt, true,
                                 &workspace, &err))
        {
          spdlog::warn("SingleInstance persist: CreateWorkspace failed: {}",
                       err.empty() ? "unknown" : err);
          return;
        }
      }
      else
      {
        auto it = std::find_if(workspaces.begin(), workspaces.end(),
                               [](const auto &row)
                               { return row.is_default; });
        if (it != workspaces.end())
        {
          workspace = *it;
        }
        else
        {
          workspace = *std::max_element(
              workspaces.begin(), workspaces.end(),
              [](const auto &a, const auto &b)
              { return a.last_opened_at_ms < b.last_opened_at_ms; });
        }
      }

      nlohmann::json prefs = nlohmann::json::object();
      if (workspace.ui_prefs_json)
      {
        try
        {
          const auto parsed = nlohmann::json::parse(*workspace.ui_prefs_json);
          if (parsed.is_object())
          {
            prefs = parsed;
          }
        }
        catch (...)
        {
        }
      }

      std::string active_tab_id = prefs.value("active_tab_id", "");
      if (!active_tab_id.empty())
      {
        const auto tab = api.GetTab(active_tab_id, &err);
        if (!tab || tab->workspace_id != workspace.workspace_id)
        {
          active_tab_id.clear();
        }
      }

      if (active_tab_id.empty())
      {
        std::vector<store::TabRow> tabs;
        if (api.ListTabs(workspace.workspace_id, &tabs, &err) && !tabs.empty())
        {
          active_tab_id = tabs.front().tab_id;
        }
      }

      if (active_tab_id.empty())
      {
        store::TabRow tab;
        if (!api.CreateTab(workspace.workspace_id, "New tab", url, "#94a3b8",
                           "unloaded", std::nullopt, std::nullopt, &tab, &err))
        {
          spdlog::warn("SingleInstance persist: CreateTab failed: {}",
                       err.empty() ? "unknown" : err);
          return;
        }
        active_tab_id = tab.tab_id;
      }
      else
      {
        auto tab = api.GetTab(active_tab_id, &err);
        if (tab)
        {
          tab->url_last = url;
          if (tab->title_last.empty())
          {
            tab->title_last = "New tab";
          }
          if (!api.UpsertTabRow(*tab, &err))
          {
            spdlog::warn("SingleInstance persist: UpsertTabRow failed: {}",
                         err.empty() ? "unknown" : err);
          }
        }
      }

      prefs["active_tab_id"] = active_tab_id;
      workspace.ui_prefs_json = util::DumpCanonical(prefs);
      workspace.updated_at_ms = NowUnixMs();
      workspace.last_opened_at_ms = NowUnixMs();
      if (!api.UpsertWorkspaceRow(workspace, &err))
      {
        spdlog::warn("SingleInstance persist: UpsertWorkspace failed: {}",
                     err.empty() ? "unknown" : err);
      }

      std::vector<store::PaneRow> panes;
      std::string pane_id;
      if (api.ListPanes(workspace.workspace_id, &panes, &err))
      {
        for (const auto &pane : panes)
        {
          if (pane.tab_id == active_tab_id)
          {
            pane_id = pane.pane_id;
            break;
          }
        }
      }
      if (pane_id.empty())
      {
        store::PaneRow pane;
        if (api.CreatePane(workspace.workspace_id, active_tab_id, 40, 40, 420, 280,
                           std::nullopt, true, &pane, &err))
        {
          pane_id = pane.pane_id;
        }
        else
        {
          spdlog::warn("SingleInstance persist: CreatePane failed: {}",
                       err.empty() ? "unknown" : err);
        }
      }
      else
      {
        if (!api.FocusPane(workspace.workspace_id, pane_id, &err) && !err.empty())
        {
          spdlog::warn("SingleInstance persist: FocusPane failed: {}", err);
        }
      } });
    spdlog::info("SingleInstance persisted open-url url={}", url);
  }

  void MainWindow::ActivateWindow()
  {
    if (!hwnd_)
    {
      return;
    }
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
  }

  bool MainWindow::TryStartExitCache()
  {
    if (closing_ || exit_cache_pending_)
    {
      return false;
    }
    if (!offline_cache_manager_ || !live_manager_ || !live_manager_->attached())
    {
      return false;
    }
    if (!ui_browser_)
    {
      return false;
    }

    exit_cache_pending_ = true;
    const auto tab_id = live_manager_->attached_tab_id();
    const std::string script =
        "window.dispatchEvent(new CustomEvent('app-exit-cache', { detail: { tab_id: '" +
        tab_id + "' } }));";
    ui_browser_->GetMainFrame()->ExecuteJavaScript(script, "app://ui/index.html", 0);
    spdlog::info("Exit cache requested tab_id={}", tab_id);

    PostDelayedToUi(30000, [this]()
                    {
      if (!exit_cache_pending_) {
        return;
      }
      spdlog::warn("Exit cache timed out, closing window");
      exit_cache_pending_ = false;
      CloseBrowsers(); });
    return true;
  }

  void MainWindow::CreateBrowsers()
  {
    CefRegisterSchemeHandlerFactory("app", "ui",
                                    new UiSchemeHandlerFactory(config_.ui_dist_dir));
    CefRegisterSchemeHandlerFactory("app", "offline",
                                    new OfflineSchemeHandlerFactory(util::GetAppDataDir()));

    RECT client;
    GetClientRect(hwnd_, &client);
    const auto layout = ComputeSplitLayout(client, config_.ui_ratio);

    // UI browser (left).
    CefWindowInfo ui_info;
    ui_info.SetAsChild(hwnd_, CefRect(layout.ui.left, layout.ui.top,
                                      layout.ui.right - layout.ui.left,
                                      layout.ui.bottom - layout.ui.top));

    CefBrowserSettings ui_settings;
    auto ipc_router = new IpcRouter(this);
    ui_handler_ = new ClientHandler(BrowserRole::kUi, this, ipc_router);
    CefRequestContextSettings ui_ctx_settings;
    ui_ctx_settings.persist_session_cookies = 0;
    auto ui_context = CefRequestContext::CreateContext(ui_ctx_settings, nullptr);
    CefBrowserHost::CreateBrowser(ui_info, ui_handler_, "app://ui/index.html",
                                  ui_settings, nullptr, ui_context);

    // Web browser (live pane).
    CefWindowInfo web_info;
    web_info.SetAsChild(hwnd_, CefRect(layout.web.left, layout.web.top,
                                       layout.web.right - layout.web.left,
                                       layout.web.bottom - layout.web.top));

    CefBrowserSettings web_settings;
    web_handler_ = new ClientHandler(BrowserRole::kWeb, this, nullptr);
    CefBrowserHost::CreateBrowser(web_info, web_handler_, config_.initial_url,
                                  web_settings, nullptr, nullptr);
  }

  void MainWindow::ResizeBrowsers()
  {
    if (!hwnd_)
    {
      return;
    }
    RECT client;
    GetClientRect(hwnd_, &client);
    const auto layout = ComputeSplitLayout(client, config_.ui_ratio);

    if (ui_browser_)
    {
      const auto hwnd = ui_browser_->GetHost()->GetWindowHandle();
      ::SetWindowPos(hwnd, nullptr, layout.ui.left, layout.ui.top,
                     layout.ui.right - layout.ui.left,
                     layout.ui.bottom - layout.ui.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ApplyWebPanelBounds();
  }

  void MainWindow::ApplyWebPanelBounds()
  {
    if (!web_browser_)
    {
      return;
    }
    const auto hwnd = web_browser_->GetHost()->GetWindowHandle();
    if (!hwnd)
    {
      return;
    }
    const int width = std::max(1, live_bounds_.width);
    const int height = std::max(1, live_bounds_.height);
    if (live_visible_)
    {
      ::SetWindowPos(hwnd, HWND_TOP, live_bounds_.x, live_bounds_.y, width, height,
                     SWP_NOACTIVATE);
      ::ShowWindow(hwnd, SW_SHOWNA);
    }
    else
    {
      ::SetWindowPos(hwnd, nullptr, 0, 0, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
      ::ShowWindow(hwnd, SW_HIDE);
    }
  }

  void MainWindow::CloseBrowsers()
  {
    if (closing_)
    {
      return;
    }
    exit_cache_pending_ = false;
    closing_ = true;

    if (web_devtools_)
    {
      web_devtools_->Detach();
      web_devtools_ = nullptr;
    }

    if (ui_browser_)
    {
      ui_browser_->GetHost()->CloseBrowser(false);
    }
    if (web_browser_)
    {
      web_browser_->GetHost()->CloseBrowser(false);
    }

    if (!ui_browser_ && !web_browser_)
    {
      DestroyWindow(hwnd_);
    }
  }

} // namespace aw
