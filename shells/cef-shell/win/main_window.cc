#include "cef-shell/win/main_window.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "cef-shell/cef_task_runner.h"
#include "cef-shell/ipc_router.h"
#include "cef-shell/message_names.h"
#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_parser.h"
#include "include/cef_process_message.h"
#include "include/cef_task.h"
#include "include/cef_request_context.h"
#include "integrations/log_indexer_service.h"
#include "integrations/workspace_snapshot.h"
#include "cef-shell/cef_browser_surface.h"
#include "nlohmann/json.hpp"
#include "spdlog/spdlog.h"
#include "store/dtos.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw
{
  namespace
  {

    const wchar_t kWindowClassName[] = L"IntegritellentMainWindow";

    std::string SanitizeEnvIdForPath(const std::string &env_id)
    {
      std::string out;
      out.reserve(env_id.size());
      for (char ch : env_id)
      {
        const bool ok =
            (ch >= 'a' && ch <= 'z') ||
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '_';
        out.push_back(ok ? ch : '_');
      }
      if (out.empty())
      {
        return "env_default";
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

    bool IsUiThread()
    {
      return CefCurrentlyOn(TID_UI);
    }

    bool IsHttpOrHttpsUrl(const CefString &url)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        return false;
      }
      const auto scheme = CefString(&parts.scheme).ToString();
      return scheme == "http" || scheme == "https";
    }

    CefRect ToCefRect(const shell_api::Rect &bounds)
    {
      return CefRect(bounds.x,
                     bounds.y,
                     std::max(1, bounds.width),
                     std::max(1, bounds.height));
    }

    std::shared_ptr<shell_api::IBrowserSurface> AsBrowserSurface(CefRefPtr<CefBrowser> browser)
    {
      if (!browser)
      {
        return nullptr;
      }
      return std::make_shared<shells::cef::CefBrowserSurface>(std::move(browser));
    }

    CefRefPtr<CefBrowser> AsCefBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser)
    {
      auto cef_surface = std::dynamic_pointer_cast<shells::cef::CefBrowserSurface>(browser);
      return cef_surface ? cef_surface->browser() : nullptr;
    }

    nlohmann::json LivePaneStateToJson(const LivePaneState &state)
    {
      nlohmann::json out;
      out["attached"] = state.attached;
      out["pane_id"] = state.pane_id.empty() ? nullptr : nlohmann::json(state.pane_id);
      out["tab_id"] = state.tab_id.empty() ? nullptr : nlohmann::json(state.tab_id);
      out["url"] = state.url.empty() ? nullptr : nlohmann::json(state.url);
      out["title"] = state.title.empty() ? nullptr : nlohmann::json(state.title);
      out["can_back"] = state.can_back;
      out["can_forward"] = state.can_forward;
      out["loading"] = state.loading;
      out["attached_count"] = state.attached_count;
      out["attach_generation"] = state.attach_generation;
      return out;
    }

  } // namespace

  MainWindow::MainWindow(AppStartupConfig config) : config_(std::move(config))
  {
    // Keep automation constrained to loopback origins by default.
    risk_policy_.origin_allowlist = {"http://localhost", "http://127.0.0.1"};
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
    if (!task_runner_)
    {
      task_runner_ = std::make_shared<shells::cef::CefTaskRunner>();
    }
    offline_cache_manager_ =
        std::make_unique<aw::app::OfflineCacheManager>(this, store_worker_, task_runner_);
    const auto log_path = util::GetActionsLogPath();
    {
      std::string err;
      if (!util::EnsureActionsLogExists(log_path, &err))
      {
        spdlog::warn("ACTIONS_LOG_BOOTSTRAP_FAILED path={} error={}",
                     log_path.string(), err);
      }
    }
    snapshotter_ = std::make_unique<integrations::Snapshotter>(store_worker_, task_runner_, this);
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
    if (offline_cache_manager_)
    {
      offline_cache_manager_.reset();
    }
    // Join the store worker before destroying the snapshotter: a timed-out
    // LogIndexerService::Stop() detaches its thread with a store task still in
    // flight, and that task calls OnLogEvent on the sink. Only after the worker
    // thread is joined is it safe to free the sink.
    if (store_worker_)
    {
      store_worker_->StopAndJoin();
      store_worker_.reset();
    }
    if (snapshotter_)
    {
      snapshotter_.reset();
    }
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
    const std::string path_utf8 = aw::util::PathToUtf8(log_path);
    store_worker_->Post([path_utf8, last_offset](store::StoreApi &api)
                        {
      store::LogIndexStateRow state;
      state.source = "ui";
      state.file_path = path_utf8;
      state.last_offset = last_offset;
      state.updated_at_ms = aw::util::NowUnixMs();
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
    if (!IsUiThread())
    {
      CefPostTask(TID_UI, new LambdaTask([this]()
                                         { RequestClose(); }));
      return;
    }
    RequestAppClose();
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
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1400,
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
    if (url.empty())
    {
      return;
    }
    if (!live_manager_)
    {
      spdlog::warn("openUrl dropped: live manager unavailable");
      return;
    }
    std::string target_pane = live_manager_->focused_pane_id();
    if (target_pane.empty())
    {
      const auto states = live_manager_->GetStates();
      if (!states.empty())
      {
        target_pane = states.front().pane_id;
      }
    }
    if (target_pane.empty())
    {
      spdlog::warn("openUrl dropped: no live pane available");
      return;
    }
    std::string err;
    if (!live_manager_->Navigate(target_pane, url, &err))
    {
      spdlog::warn("openUrl navigate failed: {}", err.empty() ? "unknown" : err);
    }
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

  void MainWindow::OnBrowserCreated(BrowserRole role,
                                    CefRefPtr<CefBrowser> browser,
                                    const std::string &pane_id)
  {
    if (browser)
    {
      browser_entries_[browser->GetIdentifier()] = BrowserEntry{role, pane_id};
    }
    if (role == BrowserRole::kUi)
    {
      ui_browser_ = browser;
      ProcessExternalCommands();
    }
    else if (browser && !pane_id.empty())
    {
      const int browser_id = browser->GetIdentifier();
      live_browser_id_to_pane_[browser_id] = pane_id;
      live_active_browser_id_by_pane_[pane_id] = browser_id;
      NotifyLiveStateChanged(pane_id);
    }
    ResizeBrowsers();
  }

  void MainWindow::OnBrowserBeforeClose(BrowserRole role,
                                        CefRefPtr<CefBrowser> browser,
                                        const std::string &pane_id)
  {
    const int browser_id = browser ? browser->GetIdentifier() : -1;
    if (browser_id > 0)
    {
      browser_entries_.erase(browser_id);
    }

    if (role == BrowserRole::kUi)
    {
      ui_browser_ = nullptr;
      ui_title_.clear();
      ui_ready_ = false;
    }
    else
    {
      std::string resolved_pane_id = pane_id;
      if (browser_id > 0)
      {
        auto id_it = live_browser_id_to_pane_.find(browser_id);
        if (id_it != live_browser_id_to_pane_.end())
        {
          resolved_pane_id = id_it->second;
          live_browser_id_to_pane_.erase(id_it);
        }
      }

      bool is_active_browser_close = false;
      if (!resolved_pane_id.empty())
      {
        auto active_it = live_active_browser_id_by_pane_.find(resolved_pane_id);
        if (active_it != live_active_browser_id_by_pane_.end() &&
            (browser_id <= 0 || active_it->second == browser_id))
        {
          is_active_browser_close = true;
          live_active_browser_id_by_pane_.erase(active_it);
        }
      }

      // Ignore stale close callbacks from old browser instances for the same pane_id.
      if (is_active_browser_close)
      {
        if (live_manager_)
        {
          live_manager_->OnBrowserDestroyed(
              resolved_pane_id,
              browser ? browser->GetIdentifier() : 0);
        }
        if (!resolved_pane_id.empty())
        {
          live_handlers_.erase(resolved_pane_id);
        }
        NotifyLiveStateChanged(resolved_pane_id, true);
      }
    }

    MaybeQuitMessageLoop();
  }

  void MainWindow::OnBrowserTitleChange(BrowserRole role,
                                        const std::string &title,
                                        const std::string &pane_id)
  {
    if (role == BrowserRole::kUi)
    {
      ui_title_ = title;
    }
    else if (live_manager_ && !pane_id.empty())
    {
      live_manager_->OnTitleChange(pane_id, title);
      NotifyLiveStateChanged(pane_id);
    }
  }

  void MainWindow::OnBrowserAddressChange(BrowserRole role,
                                          const std::string &url,
                                          const std::string &pane_id)
  {
    if (role != BrowserRole::kWeb)
    {
      return;
    }
    if (live_manager_ && !pane_id.empty())
    {
      live_manager_->OnAddressChange(pane_id, url);
      NotifyLiveStateChanged(pane_id);
    }
  }

  void MainWindow::OnBrowserLoadStateChange(BrowserRole role,
                                            bool is_loading,
                                            bool can_go_back,
                                            bool can_go_forward,
                                            const std::string &pane_id)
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
    if (live_manager_ && !pane_id.empty())
    {
      live_manager_->OnLoadStateChange(pane_id, is_loading, can_go_back, can_go_forward);
      NotifyLiveStateChanged(pane_id);
    }
  }

  CefRefPtr<CefRequestContext> MainWindow::GetOrCreateEnvRequestContext(const std::string &env_id)
  {
    // CefRequestContext::CreateContext is UI-thread only, and env_request_contexts_
    // is guarded by nothing but that thread affinity. Warning and continuing would
    // race the map, so refuse; callers must treat nullptr as a hard failure rather
    // than fall back to the global request context.
    if (!IsUiThread())
    {
      spdlog::error("GetOrCreateEnvRequestContext refused off UI thread env_id={}", env_id);
      return nullptr;
    }
    const std::string effective_env = env_id.empty() ? "env_default" : env_id;
    auto it = env_request_contexts_.find(effective_env);
    if (it != env_request_contexts_.end() && it->second)
    {
      return it->second;
    }

    const auto cache_dir =
        util::GetAppDataDir() / "env_cache" / SanitizeEnvIdForPath(effective_env);
    try
    {
      util::EnsureDir(cache_dir);
    }
    catch (const std::exception &e)
    {
      spdlog::warn("GetOrCreateEnvRequestContext ensure dir failed env={} err={}",
                   effective_env, e.what());
    }

    CefRequestContextSettings ctx_settings;
    const auto cache_path = aw::util::PathToUtf8(cache_dir);
    CefString(&ctx_settings.cache_path) = cache_path;
    auto context = CefRequestContext::CreateContext(ctx_settings, nullptr);
    env_request_contexts_[effective_env] = context;
    return context;
  }

  std::shared_ptr<shell_api::IBrowserSurface> MainWindow::CreateLiveBrowser(
      const std::string &pane_id,
      const std::string &env_id,
      const shell_api::Rect &bounds,
      std::string *error)
  {
    if (!IsUiThread())
    {
      if (error)
      {
        *error = "CreateLiveBrowser must run on UI thread";
      }
      return nullptr;
    }

    if (!hwnd_)
    {
      if (error)
        *error = "main window not ready";
      return nullptr;
    }

    CefWindowInfo web_info;
    const auto cef_bounds = ToCefRect(bounds);
    web_info.SetAsChild(hwnd_, cef_bounds);

    CefBrowserSettings web_settings;
    auto request_context = GetOrCreateEnvRequestContext(env_id);
    if (!request_context)
    {
      // Passing a null context makes CEF fall back to the global one, which would
      // silently drop the per-environment isolation this pane was asked for.
      if (error)
      {
        *error = "failed to create request context for env " +
                 (env_id.empty() ? std::string("env_default") : env_id);
      }
      return nullptr;
    }

    auto handler = new ClientHandler(BrowserRole::kWeb, this, nullptr, pane_id);
    live_handlers_[pane_id] = handler;
    auto browser =
        CefBrowserHost::CreateBrowserSync(web_info, handler, "about:blank",
                                          web_settings, nullptr, request_context);
    if (!browser)
    {
      // Otherwise the handler stays registered for a pane that has no browser and
      // later close/detach bookkeeping resolves against a stale entry.
      live_handlers_.erase(pane_id);
      if (error)
      {
        *error = "CreateBrowserSync failed";
      }
    }
    return AsBrowserSurface(browser);
  }

  void MainWindow::CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser)
  {
    const auto cef_browser = AsCefBrowser(browser);
    if (!cef_browser)
    {
      return;
    }
    if (!IsUiThread())
    {
      CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                         { CloseLiveBrowser(browser); }));
      return;
    }
    cef_browser->GetHost()->CloseBrowser(false);
  }

  void MainWindow::SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                                        const shell_api::Rect &bounds,
                                        bool visible)
  {
    const auto cef_browser = AsCefBrowser(browser);
    if (!cef_browser)
    {
      return;
    }
    if (!IsUiThread())
    {
      CefPostTask(TID_UI, new LambdaTask([this, browser, bounds, visible]()
                                         { SetLiveBrowserBounds(browser, bounds, visible); }));
      return;
    }
    const auto hwnd = cef_browser->GetHost()->GetWindowHandle();
    if (!hwnd)
    {
      return;
    }
    const int width = std::max(1, bounds.width);
    const int height = std::max(1, bounds.height);
    if (visible)
    {
      ::SetWindowPos(hwnd, nullptr, bounds.x, bounds.y, width, height,
                     SWP_NOZORDER | SWP_NOACTIVATE);
      ::ShowWindow(hwnd, SW_SHOWNA);
    }
    else
    {
      ::SetWindowPos(hwnd, nullptr, 0, 0, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
      ::ShowWindow(hwnd, SW_HIDE);
    }
  }

  void MainWindow::FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser)
  {
    const auto cef_browser = AsCefBrowser(browser);
    if (!cef_browser)
    {
      return;
    }
    if (!IsUiThread())
    {
      CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                         { FocusLiveBrowser(browser); }));
      return;
    }
    const auto hwnd = cef_browser->GetHost()->GetWindowHandle();
    if (!hwnd)
    {
      return;
    }
    ::SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ::SetFocus(hwnd);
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
      if (live_manager_ && !live_manager_->focused_pane_id().empty())
      {
        live_manager_->FocusPane(live_manager_->focused_pane_id());
      }
      else if (ui_browser_)
      {
        ::SetFocus(ui_browser_->GetHost()->GetWindowHandle());
      }
      return 0;
    }
    case WM_CLOSE:
    {
      if (close_state_ == CloseState::kRunning && TryStartExitCache())
      {
        return 0;
      }
      RequestAppClose();
      return 0;
    }
    case WM_DESTROY:
    {
      host_window_destroyed_ = true;
      close_state_ = CloseState::kHostWindowDestroyed;
      MaybeQuitMessageLoop();
      return 0;
    }
    case WM_NCDESTROY:
    {
      SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
      hwnd_ = nullptr;
      host_window_destroyed_ = true;
      close_state_ = CloseState::kHostWindowDestroyed;
      MaybeQuitMessageLoop();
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
    SendUiEvent("external-open-url", payload.dump());
  }

  void MainWindow::SendUiEvent(const std::string &event_name, const std::string &payload_json)
  {
    if (!ui_browser_ || event_name.empty())
    {
      return;
    }
    auto frame = ui_browser_->GetMainFrame();
    if (!frame)
    {
      return;
    }
    auto message = CefProcessMessage::Create(cefipc::kUiEventMessageName);
    auto args = message->GetArgumentList();
    args->SetString(0, event_name);
    args->SetString(1, payload_json);
    frame->SendProcessMessage(PID_RENDERER, message);
  }

  void MainWindow::NotifyLiveStateChanged(const std::string &pane_id, bool removed)
  {
    if (pane_id.empty())
    {
      return;
    }

    nlohmann::json payload;
    payload["pane_id"] = pane_id;

    if (!removed && live_manager_)
    {
      const auto state = live_manager_->GetState(pane_id);
      if (state)
      {
        payload["state"] = LivePaneStateToJson(*state);
      }
      else
      {
        removed = true;
      }
    }

    if (removed)
    {
      payload["removed"] = true;
    }

    SendUiEvent("live-state-changed", payload.dump());
  }

  void MainWindow::OnPopupRequested(const std::string &opener_pane_id,
                                    const std::string &target_url,
                                    const std::string &disposition,
                                    bool user_gesture)
  {
    if (!ui_browser_ || target_url.empty())
    {
      spdlog::warn("OnPopupRequested dropped: ui_browser_ not ready or empty url");
      return;
    }
    // Dispatch a custom event to the UI to create a new tab and pane for this popup
    nlohmann::json payload;
    payload["url"] = target_url;
    payload["opener_pane_id"] = opener_pane_id;
    payload["disposition"] = disposition;
    payload["user_gesture"] = user_gesture;
    SendUiEvent("popup-open-url", payload.dump());
    spdlog::info("OnPopupRequested dispatched to UI url={} opener_pane_id={}", target_url, opener_pane_id);
  }

  void MainWindow::OnLinkClickRequested(const std::string &opener_pane_id,
                                        const std::string &target_url,
                                        const std::string &anchor_text,
                                        const std::string &source)
  {
    if (!ui_browser_ || target_url.empty())
    {
      return;
    }

    nlohmann::json payload;
    payload["url"] = target_url;
    payload["opener_pane_id"] = opener_pane_id;
    payload["anchor_text"] = anchor_text;
    payload["source"] = source;
    SendUiEvent("link-click-open-url", payload.dump());
    spdlog::info("OnLinkClickRequested dispatched source={} url={} opener={}",
                 source, target_url, opener_pane_id);
  }

  void MainWindow::InjectLinkCaptureScript(CefRefPtr<CefBrowser> browser,
                                           const std::string &pane_id)
  {
    if (!browser || pane_id.empty())
    {
      return;
    }
    auto frame = browser->GetMainFrame();
    if (!frame)
    {
      return;
    }
    if (!IsHttpOrHttpsUrl(frame->GetURL()))
    {
      return;
    }

    const std::string pane_json = nlohmann::json(pane_id).dump();
    const std::string script =
        "(function(){"
        "try{"
        "if(window.__integritellentLinkCaptureInstalled){return;}"
        "window.__integritellentLinkCaptureInstalled=true;"
        "const paneId=" +
        pane_json +
        ";"
        "document.addEventListener('click', function(event){"
        "if(!event||event.defaultPrevented){return;}"
        "if(event.button!==0){return;}"
        "if(event.metaKey||event.ctrlKey||event.shiftKey||event.altKey){return;}"
        "let node=event.target;"
        "while(node&&node.tagName!=='A'){node=node.parentElement;}"
        "if(!node){return;}"
        "const href=node.href||node.getAttribute('href')||'';"
        "if(!href){return;}"
        "let text=(node.textContent||'').trim();"
        "if(text.length>240){text=text.slice(0,240);}"
        "if(typeof globalThis.__integritellentReportLinkClick!=='function'){return;}"
        "event.preventDefault();"
        "globalThis.__integritellentReportLinkClick(JSON.stringify({pane_id:paneId,href,text}));"
        "}, true);"
        "}catch(_err){}"
        "})();";
    frame->ExecuteJavaScript(script, frame->GetURL(), 0);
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

      std::vector<store::DesktopNodeRow> nodes;
      if (!api.ListDesktopNodes(workspace.workspace_id, &nodes, &err))
      {
        spdlog::warn("SingleInstance persist: ListDesktopNodes failed: {}",
                     err.empty() ? "unknown" : err);
        return;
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

      auto logical_tab_id_for = [](const store::DesktopNodeRow &node)
      {
        if (node.source_tab_id && !node.source_tab_id->empty())
        {
          return *node.source_tab_id;
        }
        return node.node_id;
      };

      auto node_order = [](const store::DesktopNodeRow &a, const store::DesktopNodeRow &b)
      {
        if (a.is_focused != b.is_focused)
        {
          return a.is_focused && !b.is_focused;
        }
        if (a.state != b.state)
        {
          return a.state == "open" && b.state != "open";
        }
        if (a.z_index != b.z_index)
        {
          return a.z_index > b.z_index;
        }
        return a.updated_at_ms > b.updated_at_ms;
      };

      const std::string preferred_tab_id = prefs.value("active_tab_id", "");
      std::sort(nodes.begin(), nodes.end(), node_order);

      store::DesktopNodeRow *target_node = nullptr;
      for (auto &node : nodes)
      {
        if (node.node_type != "pane" || node.state != "open")
        {
          continue;
        }
        if (!preferred_tab_id.empty() && logical_tab_id_for(node) == preferred_tab_id)
        {
          target_node = &node;
          break;
        }
      }
      if (!target_node)
      {
        for (auto &node : nodes)
        {
          if (node.node_type != "pane" || node.state != "open")
          {
            continue;
          }
          target_node = &node;
          break;
        }
      }

      std::string active_tab_id = preferred_tab_id;
      std::string target_node_id;
      if (target_node)
      {
        target_node->url = url;
        if (!target_node->title || target_node->title->empty())
        {
          target_node->title = "New tab";
        }
        if (!target_node->color || target_node->color->empty())
        {
          target_node->color = "#94a3b8";
        }
        if (!target_node->resume_state || target_node->resume_state->empty())
        {
          target_node->resume_state = "unloaded";
        }
        target_node->state = "open";
        target_node->is_focused = true;
        target_node->updated_at_ms = aw::util::NowUnixMs();
        if (!api.UpsertDesktopNodeRow(*target_node, &err))
        {
          spdlog::warn("SingleInstance persist: UpsertDesktopNodeRow failed: {}",
                       err.empty() ? "unknown" : err);
          return;
        }
        target_node_id = target_node->node_id;
        active_tab_id = logical_tab_id_for(*target_node);
      }
      else
      {
        std::optional<std::string> source_tab_id;
        if (!active_tab_id.empty())
        {
          source_tab_id = active_tab_id;
        }
        else
        {
          for (const auto &node : nodes)
          {
            if (node.node_type != "pane")
            {
              continue;
            }
            active_tab_id = logical_tab_id_for(node);
            source_tab_id = active_tab_id;
            break;
          }
        }

        store::DesktopNodeRow created;
        if (!api.CreateDesktopNode(workspace.workspace_id,
                                   "pane",
                                   "open",
                                   std::optional<std::string>("New tab"),
                                   std::optional<std::string>(url),
                                   std::nullopt,
                                   std::optional<std::string>("#94a3b8"),
                                   false,
                                   std::optional<std::string>("unloaded"),
                                   std::nullopt,
                                   std::nullopt,
                                   std::nullopt,
                                   40.0,
                                   40.0,
                                   420.0,
                                   280.0,
                                   std::nullopt,
                                   true,
                                   source_tab_id,
                                   &created,
                                   &err))
        {
          spdlog::warn("SingleInstance persist: CreateDesktopNode failed: {}",
                       err.empty() ? "unknown" : err);
          return;
        }
        target_node_id = created.node_id;
        active_tab_id = logical_tab_id_for(created);
      }

      if (!api.FocusDesktopNode(workspace.workspace_id, target_node_id, &err))
      {
        spdlog::warn("SingleInstance persist: FocusDesktopNode failed: {}",
                     err.empty() ? "unknown" : err);
      }

      prefs["active_tab_id"] = active_tab_id;
      workspace.ui_prefs_json = util::DumpCanonical(prefs);
      workspace.updated_at_ms = aw::util::NowUnixMs();
      workspace.last_opened_at_ms = aw::util::NowUnixMs();
      if (!api.UpsertWorkspaceRow(workspace, &err))
      {
        spdlog::warn("SingleInstance persist: UpsertWorkspace failed: {}",
                     err.empty() ? "unknown" : err);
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
    if (close_state_ != CloseState::kRunning || exit_cache_pending_)
    {
      return false;
    }
    if (!offline_cache_manager_ || !live_manager_)
    {
      return false;
    }
    if (!ui_browser_)
    {
      return false;
    }

    std::string pane_id = live_manager_->focused_pane_id();
    if (pane_id.empty())
    {
      const auto states = live_manager_->GetStates();
      if (!states.empty())
      {
        pane_id = states.front().pane_id;
      }
    }
    if (pane_id.empty())
    {
      return false;
    }
    const auto state = live_manager_->GetState(pane_id);
    if (!state || !state->attached)
    {
      return false;
    }
    exit_cache_pending_ = true;
    const auto tab_id = state->tab_id;
    SendUiEvent("app-exit-cache", nlohmann::json{{"tab_id", tab_id}, {"pane_id", pane_id}}.dump());
    spdlog::info("Exit cache requested tab_id={}", tab_id);

    PostDelayedToUi(30000, [this]()
                    {
      if (!exit_cache_pending_) {
        return;
      }
      spdlog::warn("Exit cache timed out, closing window");
      exit_cache_pending_ = false;
      RequestAppClose(); });
    return true;
  }

  void MainWindow::CreateBrowsers()
  {
    // Scheme handler factories are registered in main.cc immediately after CefInitialize.
    // This ensures the app:// scheme is ready before any browser is created.
    spdlog::info("Navigating UI to app://ui/index.html");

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
    // Use the global request context (nullptr) so that scheme handler factories
    // registered via CefRegisterSchemeHandlerFactory are available.
    // Custom request contexts do NOT automatically inherit global scheme handlers.
    CefBrowserHost::CreateBrowser(ui_info, ui_handler_, "app://ui/index.html",
                                  ui_settings, nullptr, nullptr);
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
  }

  void MainWindow::RequestAppClose()
  {
    if (!IsUiThread())
    {
      CefPostTask(TID_UI, new LambdaTask([this]()
                                         { RequestAppClose(); }));
      return;
    }

    if (close_state_ == CloseState::kHostWindowClosing ||
        close_state_ == CloseState::kHostWindowDestroyed ||
        close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    exit_cache_pending_ = false;

    if (close_state_ == CloseState::kRunning)
    {
      close_state_ = CloseState::kWaitingForBrowserClose;
      RequestAllBrowsersClose();
    }

    if (!ui_browser_)
    {
      FinalizeHostWindowClose();
      return;
    }

    auto host = ui_browser_->GetHost();
    if (!host)
    {
      FinalizeHostWindowClose();
      return;
    }

    if (host->TryCloseBrowser())
    {
      FinalizeHostWindowClose();
    }
  }

  void MainWindow::RequestAllBrowsersClose()
  {
    if (live_manager_)
    {
      live_manager_->DetachAll();
    }
  }

  void MainWindow::FinalizeHostWindowClose()
  {
    if (close_state_ == CloseState::kHostWindowClosing ||
        close_state_ == CloseState::kHostWindowDestroyed ||
        close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    if (!hwnd_)
    {
      host_window_destroyed_ = true;
      close_state_ = CloseState::kHostWindowDestroyed;
      MaybeQuitMessageLoop();
      return;
    }

    close_state_ = CloseState::kHostWindowClosing;
    DestroyWindow(hwnd_);
  }

  void MainWindow::MaybeQuitMessageLoop()
  {
    if (close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    if (!host_window_destroyed_)
    {
      return;
    }

    if (!browser_entries_.empty())
    {
      return;
    }

    close_state_ = CloseState::kMessageLoopQuit;
    CefQuitMessageLoop();
  }

} // namespace aw
