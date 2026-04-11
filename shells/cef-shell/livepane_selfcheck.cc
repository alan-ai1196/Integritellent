#include "cef-shell/livepane_selfcheck.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "app/live_browser_manager.h"
#include "cef-shell/cef_browser_surface.h"
#include "cef-shell/runner_browser_window.h"
#include "cef-shell/runner_platform_support.h"
#include "cef-shell/runner_selfcheck_support.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_display_handler.h"
#include "include/cef_frame.h"
#include "include/cef_life_span_handler.h"
#include "include/cef_load_handler.h"
#include "include/cef_task.h"
#include "runner-common/selfcheck_projection_support.h"
#include "spdlog/spdlog.h"
#include "store/store_api.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace aw::runner
{
  using aw::runner::shared::CreateSelfcheckPaneProjection;
  using aw::runner::shared::SelfcheckPaneProjection;

  class LivePaneSelfcheck;

  namespace
  {
    class LivePaneLambdaTask final : public CefTask
    {
    public:
      explicit LivePaneLambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LivePaneLambdaTask);
    };
  } // namespace

  class LivePaneSelfcheckClient final : public CefClient,
                                        public CefLifeSpanHandler,
                                        public CefDisplayHandler,
                                        public CefLoadHandler
  {
  public:
    LivePaneSelfcheckClient(LivePaneSelfcheck *owner, std::string pane_id)
        : owner_(owner), pane_id_(std::move(pane_id)) {}

    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }

    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
    void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;
    void OnTitleChange(CefRefPtr<CefBrowser> browser,
                       const CefString &title) override;
    void OnAddressChange(CefRefPtr<CefBrowser> browser,
                         CefRefPtr<CefFrame> frame,
                         const CefString &url) override;
    void OnLoadingStateChange(CefRefPtr<CefBrowser> browser,
                              bool isLoading,
                              bool canGoBack,
                              bool canGoForward) override;

  private:
    LivePaneSelfcheck *owner_ = nullptr;
    std::string pane_id_;

    IMPLEMENT_REFCOUNTING(LivePaneSelfcheckClient);
  };

  class LivePaneSelfcheck final : public LiveBrowserHost,
                                  public std::enable_shared_from_this<LivePaneSelfcheck>
  {
  public:
    struct Params
    {
      std::string workspace_id;
      std::string tab_id;
      std::string pane_id;
      std::string tab2_id;
      std::string pane2_id;
      std::string url;
      std::string expected_title;
      shell_api::Rect bounds;
    };

    struct Result
    {
      bool ok = false;
      std::string summary;
      std::string error;
    };

    using DoneFn = std::function<void(const Result &)>;

    LivePaneSelfcheck(Params params, DoneFn done)
        : params_(std::move(params)),
          done_(std::move(done)),
          live_manager_(this)
    {
    }

    void Start()
    {
      constexpr int kWidth = 1200;
      constexpr int kHeight = 800;
      std::string error;
      if (!browser_harness_.CreateHostWindow(kWidth, kHeight, &error))
      {
        Finish(false, error.empty() ? "failed to create hidden window" : error);
        return;
      }
      BeginSteps();
    }

    void Abort(const std::string &reason)
    {
      Finish(false, reason);
    }

    void DestroyHostWindowIfNeeded()
    {
      browser_harness_.DestroyHostWindowIfNeeded();
    }

    void RequestShutdown()
    {
      browser_harness_.RequestShutdown();
    }

    void RequestShutdownAsync()
    {
      auto self = shared_from_this();
      CefPostTask(TID_UI, new LivePaneLambdaTask([self]()
                                                 { self->RequestShutdown(); }));
    }

    std::shared_ptr<shell_api::IBrowserSurface> CreateLiveBrowser(const std::string &pane_id,
                                                                  const std::string & /*env_id*/,
                                                                  const shell_api::Rect &bounds,
                                                                  std::string *error) override
    {
      if (!browser_harness_.hwnd() || !IsWindow(browser_harness_.hwnd()))
      {
        if (error)
          *error = "livepane selfcheck window not ready";
        return nullptr;
      }

      auto existing = panes_.find(pane_id);
      if (existing != panes_.end() && existing->second.browser)
      {
        return std::make_shared<aw::shells::cef::CefBrowserSurface>(existing->second.browser);
      }

      auto client = new LivePaneSelfcheckClient(this, pane_id);
      auto browser = browser_harness_.CreateBrowserSync(
          CefRect(bounds.x, bounds.y, std::max(1, bounds.width), std::max(1, bounds.height)),
          client,
          "about:blank",
          error);
      if (!browser)
      {
        if (error && error->empty())
          *error = "failed to create live browser";
        return nullptr;
      }

      PaneRuntime entry;
      entry.browser = browser;
      entry.client = client;
      entry.bounds = bounds;
      entry.visible = true;
      panes_[pane_id] = entry;
      browser_id_to_pane_[browser->GetIdentifier()] = pane_id;
      active_browser_id_by_pane_[pane_id] = browser->GetIdentifier();
      return std::make_shared<aw::shells::cef::CefBrowserSurface>(browser);
    }

    void CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      const int browser_id = cef_browser->GetIdentifier();
      auto it = browser_id_to_pane_.find(browser_id);
      if (it != browser_id_to_pane_.end())
      {
        closing_panes_.insert(it->second);
      }
      else
      {
        for (const auto &entry : panes_)
        {
          if (entry.second.browser == cef_browser)
          {
            closing_panes_.insert(entry.first);
            break;
          }
        }
      }
      auto host = cef_browser->GetHost();
      if (host)
      {
        host->TryCloseBrowser();
      }
    }

    void SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                              const shell_api::Rect &bounds,
                              bool visible) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      ApplyBrowserBounds(cef_browser,
                         CefRect(bounds.x, bounds.y, std::max(1, bounds.width), std::max(1, bounds.height)),
                         visible);
    }

    void FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      cef_browser->GetHost()->SetFocus(true);
    }

    void OnBrowserCreated(const std::string &pane_id, CefRefPtr<CefBrowser> browser)
    {
      browser_harness_.lifecycle()->OnBrowserCreated(browser);
      auto it = panes_.find(pane_id);
      if (it == panes_.end())
      {
        return;
      }
      it->second.browser = browser;
      browser_id_to_pane_[browser->GetIdentifier()] = pane_id;
      active_browser_id_by_pane_[pane_id] = browser->GetIdentifier();
    }

    void OnBrowserBeforeClose(const std::string &pane_id, CefRefPtr<CefBrowser> browser)
    {
      browser_harness_.lifecycle()->OnBrowserBeforeClose(browser);
      std::string effective_pane_id = pane_id;
      const int browser_id = browser ? browser->GetIdentifier() : -1;
      if (browser_id > 0)
      {
        auto by_id = browser_id_to_pane_.find(browser_id);
        if (by_id != browser_id_to_pane_.end())
        {
          effective_pane_id = by_id->second;
          browser_id_to_pane_.erase(by_id);
        }
      }

      bool expected = false;
      if (!effective_pane_id.empty())
      {
        auto active_it = active_browser_id_by_pane_.find(effective_pane_id);
        if (active_it != active_browser_id_by_pane_.end() &&
            (browser_id <= 0 || active_it->second == browser_id))
        {
          expected = closing_panes_.erase(effective_pane_id) > 0;
          active_browser_id_by_pane_.erase(active_it);
          live_manager_.OnBrowserDestroyed(
              effective_pane_id,
              browser ? browser->GetIdentifier() : 0);
          panes_.erase(effective_pane_id);
        }
        else
        {
          expected = true;
        }
      }

      if (!finished_ && !expected)
      {
        Finish(false, "live browser closed unexpectedly");
        return;
      }
      MaybeNotifyDone();
    }

    void OnTitleChange(const std::string &pane_id, const std::string &title)
    {
      live_manager_.OnTitleChange(pane_id, title);
    }

    void OnAddressChange(const std::string &pane_id, const std::string &url)
    {
      live_manager_.OnAddressChange(pane_id, url);
    }

    void OnLoadStateChange(const std::string &pane_id,
                           bool is_loading,
                           bool can_go_back,
                           bool can_go_forward)
    {
      live_manager_.OnLoadStateChange(pane_id, is_loading, can_go_back, can_go_forward);
    }

  private:
    struct PaneRuntime
    {
      CefRefPtr<CefBrowser> browser;
      CefRefPtr<LivePaneSelfcheckClient> client;
      shell_api::Rect bounds{0, 0, 1, 1};
      bool visible = false;
    };

    void ApplyBrowserBounds(CefRefPtr<CefBrowser> browser,
                            const CefRect &bounds,
                            bool visible)
    {
      const auto hwnd = browser ? browser->GetHost()->GetWindowHandle() : nullptr;
      if (!hwnd)
      {
        return;
      }
      const int width = std::max(1, bounds.width);
      const int height = std::max(1, bounds.height);
      if (visible)
      {
        ::SetWindowPos(hwnd, HWND_TOP, bounds.x, bounds.y, width, height, SWP_NOACTIVATE);
        ::ShowWindow(hwnd, SW_SHOWNA);
      }
      else
      {
        ::SetWindowPos(hwnd, nullptr, 0, 0, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
        ::ShowWindow(hwnd, SW_HIDE);
      }
    }

    void BeginSteps()
    {
      std::string err;
      if (!live_manager_.Attach(params_.pane_id, params_.tab_id, "env_default", params_.bounds, &err))
      {
        Finish(false, err.empty() ? "attach failed" : err);
        return;
      }
      auto state = live_manager_.GetState(params_.pane_id);
      if (!state || !state->attached || state->pane_id != params_.pane_id ||
          state->tab_id != params_.tab_id)
      {
        Finish(false, "live attach state mismatch");
        return;
      }
      if (!live_manager_.Navigate(params_.pane_id, params_.url, &err))
      {
        Finish(false, err.empty() ? "navigate failed" : err);
        return;
      }
      WaitForLoad(params_.pane_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    self->AttachSecond();
                  });
    }

    void AttachSecond()
    {
      std::string err;
      if (!live_manager_.Attach(params_.pane2_id, params_.tab2_id, "env_default", params_.bounds, &err))
      {
        Finish(false, err.empty() ? "attach second failed" : err);
        return;
      }
      if (!live_manager_.Navigate(params_.pane2_id, params_.url, &err))
      {
        Finish(false, err.empty() ? "navigate second failed" : err);
        return;
      }
      WaitForLoad(params_.pane2_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    self->VerifyBoth();
                  });
    }

    void VerifyBoth()
    {
      const auto state1 = live_manager_.GetState(params_.pane_id);
      const auto state2 = live_manager_.GetState(params_.pane2_id);
      if (!state1 || !state2)
      {
        Finish(false, "live state missing after dual attach");
        return;
      }
      if (!state1->attached || !state2->attached)
      {
        Finish(false, "live state not attached for both panes");
        return;
      }
      if (state1->attached_count != 2 || state2->attached_count != 2)
      {
        Finish(false, "live attached_count expected 2 actual=" +
                          std::to_string(state1->attached_count) + "/" +
                          std::to_string(state2->attached_count));
        return;
      }
      DetachFirst();
    }

    void DetachFirst()
    {
      std::string err;
      if (!live_manager_.Detach(params_.pane_id, &err))
      {
        Finish(false, err.empty() ? "detach first failed" : err);
        return;
      }
      const auto state2 = live_manager_.GetState(params_.pane2_id);
      if (!state2 || !state2->attached)
      {
        Finish(false, "second pane detached unexpectedly");
        return;
      }
      if (state2->attached_count != 1)
      {
        Finish(false, "live attached_count expected 1 actual=" +
                          std::to_string(state2->attached_count));
        return;
      }
      if (!live_manager_.Reload(params_.pane2_id, &err))
      {
        Finish(false, err.empty() ? "reload second failed" : err);
        return;
      }
      WaitForLoad(params_.pane2_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    auto final_state = self->live_manager_.GetState(self->params_.pane2_id);
                    self->result_.summary = "workspace_id=" + self->params_.workspace_id +
                                            " pane1_id=" + self->params_.pane_id +
                                            " pane2_id=" + self->params_.pane2_id +
                                            " url=" + (final_state ? final_state->url : "") +
                                            " title=" +
                                            (final_state ? final_state->title : "");
                    self->Finish(true, "");
                  });
    }

    void WaitForLoad(const std::string &pane_id,
                     const std::string &expected_url,
                     const std::string &expected_title,
                     std::function<void(bool, const std::string &)> done)
    {
      const auto start = std::chrono::steady_clock::now();
      auto self = shared_from_this();
      auto poll = std::make_shared<std::function<void()>>();
      *poll = [self, pane_id, expected_url, expected_title, start, poll, done]()
      {
        if (self->finished_)
        {
          return;
        }
        const auto state = self->live_manager_.GetState(pane_id);
        if (state)
        {
          const bool url_ok =
              !state->url.empty() && state->url.find(expected_url) != std::string::npos;
          const bool title_ok =
              !state->title.empty() &&
              state->title.find(expected_title) != std::string::npos;
          if (state->attached && !state->loading && url_ok && title_ok)
          {
            done(true, "");
            return;
          }
        }
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - start)
                                    .count();
        if (elapsed_ms > 10000)
        {
          done(false, "timeout waiting for live navigation");
          return;
        }
        PostDelayed(50, [poll]()
                    { (*poll)(); });
      };
      (*poll)();
    }

    void Finish(bool ok, const std::string &error)
    {
      if (finished_)
      {
        return;
      }
      finished_ = true;
      result_.ok = ok;
      result_.error = error;
      if (!ok)
      {
        spdlog::warn("livepane.selfcheck failed: {}", error);
      }
      else
      {
        spdlog::info("livepane.selfcheck completed");
      }
      spdlog::default_logger()->flush();
      live_manager_.DetachAll();
      if (panes_.empty())
      {
        MaybeNotifyDone();
        return;
      }

      auto self = shared_from_this();
      PostDelayed(500, [self]()
                  {
                    if (self->notified_ || !self->finished_)
                    {
                      return;
                    }
                    self->MaybeNotifyDone(); });
    }

    void MaybeNotifyDone()
    {
      if (notified_ || !finished_ || !panes_.empty())
      {
        return;
      }
      notified_ = true;
      if (done_)
      {
        done_(result_);
      }
    }

    Params params_;
    DoneFn done_;
    Result result_;
    LiveBrowserManager live_manager_;
    std::unordered_map<std::string, PaneRuntime> panes_;
    std::unordered_map<int, std::string> browser_id_to_pane_;
    std::unordered_map<std::string, int> active_browser_id_by_pane_;
    std::unordered_set<std::string> closing_panes_;
    RunnerBrowserHarness browser_harness_;
    bool finished_ = false;
    bool notified_ = false;
  };

  void LivePaneSelfcheckClient::OnAfterCreated(CefRefPtr<CefBrowser> browser)
  {
    if (owner_)
    {
      owner_->OnBrowserCreated(pane_id_, std::move(browser));
    }
  }

  void LivePaneSelfcheckClient::OnBeforeClose(CefRefPtr<CefBrowser> browser)
  {
    if (owner_)
    {
      owner_->OnBrowserBeforeClose(pane_id_, browser);
    }
  }

  void LivePaneSelfcheckClient::OnTitleChange(CefRefPtr<CefBrowser> /*browser*/,
                                              const CefString &title)
  {
    if (owner_)
    {
      owner_->OnTitleChange(pane_id_, title.ToString());
    }
  }

  void LivePaneSelfcheckClient::OnAddressChange(CefRefPtr<CefBrowser> /*browser*/,
                                                CefRefPtr<CefFrame> frame,
                                                const CefString &url)
  {
    if (!frame || !frame->IsMain())
    {
      return;
    }
    if (owner_)
    {
      owner_->OnAddressChange(pane_id_, url.ToString());
    }
  }

  void LivePaneSelfcheckClient::OnLoadingStateChange(CefRefPtr<CefBrowser> /*browser*/,
                                                     bool isLoading,
                                                     bool canGoBack,
                                                     bool canGoForward)
  {
    if (owner_)
    {
      owner_->OnLoadStateChange(pane_id_, isLoading, canGoBack, canGoForward);
    }
  }

  bool RunLivePaneSelfcheck(const CefMainArgs &main_args,
                            CefRefPtr<CefApp> app,
                            const std::optional<std::filesystem::path> &out_dir,
                            std::string *summary,
                            std::string *error)
  {
    std::filesystem::path base;
    if (!PrepareSelfcheckRunRoot("livepane_selfcheck", &base, error))
    {
      return false;
    }
    const auto base_w = base.wstring();

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }
    }

    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    try
    {
      aw::util::EnsureDir(log_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    const auto runner_log_path = log_dir / "IntegritellentRunner.log";
    InitLogging(runner_log_path);

    const auto html_path = aw::util::GetAppDataDir() / "livepane_selfcheck.html";
    {
      std::ofstream out(html_path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to write livepane selfcheck html";
        return false;
      }
      out << "<!doctype html><html><head><title>Live Pane Selfcheck</title></head>"
             "<body><h1>Live Pane Selfcheck</h1></body></html>";
    }
    const auto file_url = PathToFileUrl(html_path);

    struct LivePaneIds
    {
      std::string workspace_id;
      std::string tab_id;
      std::string pane_id;
      std::string tab2_id;
      std::string pane2_id;
    };

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    LivePaneIds ids;
    try
    {
      auto future = worker->Post([file_url](aw::store::StoreApi &api)
                                 {
                                   std::string err;
                                   if (!aw::store::SeedWorkspace(api, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
                                   }

                                   aw::store::WorkspaceRow workspace;
                                   if (!api.CreateWorkspace("Live Pane Selfcheck", std::nullopt, std::nullopt,
                                                            true, &workspace, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "CreateWorkspace failed" : err);
                                   }

                                   SelfcheckPaneProjection pane1;
                                   if (!CreateSelfcheckPaneProjection(api,
                                                                      workspace.workspace_id,
                                                                      "livepane_primary",
                                                                      "Live Tab 1",
                                                                      file_url,
                                                                      "#0f766e",
                                                                      "unloaded",
                                                                      std::nullopt,
                                                                      std::nullopt,
                                                                      24,
                                                                      24,
                                                                      900,
                                                                      620,
                                                                      std::nullopt,
                                                                      true,
                                                                      &pane1,
                                                                      &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 1 failed" : err);
                                   }

                                   SelfcheckPaneProjection pane2;
                                   if (!CreateSelfcheckPaneProjection(api,
                                                                      workspace.workspace_id,
                                                                      "livepane_secondary",
                                                                      "Live Tab 2",
                                                                      file_url,
                                                                      "#1d4ed8",
                                                                      "unloaded",
                                                                      std::nullopt,
                                                                      std::nullopt,
                                                                      48,
                                                                      48,
                                                                      900,
                                                                      620,
                                                                      std::nullopt,
                                                                      false,
                                                                      &pane2,
                                                                      &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 2 failed" : err);
                                   }

                                   LivePaneIds out;
                                   out.workspace_id = workspace.workspace_id;
                                   out.tab_id = pane1.tab_id;
                                   out.pane_id = pane1.pane.node_id;
                                   out.tab2_id = pane2.tab_id;
                                   out.pane2_id = pane2.pane.node_id;
                                   return out;
                                 });
      ids = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }
    worker->StopAndJoin();

    CefSettings settings;
    const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, error))
    {
      return false;
    }

    if (!CefInitialize(main_args, settings, app, nullptr))
    {
      if (error)
        *error = "CefInitialize failed";
      return false;
    }

    LivePaneSelfcheck::Params params;
    params.workspace_id = ids.workspace_id;
    params.tab_id = ids.tab_id;
    params.pane_id = ids.pane_id;
    params.tab2_id = ids.tab2_id;
    params.pane2_id = ids.pane2_id;
    params.url = file_url;
    params.expected_title = "Live Pane Selfcheck";
    params.bounds = shell_api::Rect{0, 0, 900, 620};

    LivePaneSelfcheck::Result result;
    std::shared_ptr<LivePaneSelfcheck> selfcheck;
    std::weak_ptr<LivePaneSelfcheck> selfcheck_weak;
    selfcheck = std::make_shared<LivePaneSelfcheck>(
        params, [&](const LivePaneSelfcheck::Result &r)
        {
          result = r;
          if (auto strong = selfcheck_weak.lock())
          {
            strong->RequestShutdownAsync();
          } });
    selfcheck_weak = selfcheck;

    CefPostTask(TID_UI, new LivePaneLambdaTask([selfcheck]()
                                               { selfcheck->Start(); }));
    CefPostDelayedTask(TID_UI, new LivePaneLambdaTask([selfcheck]()
                                                      { selfcheck->Abort("livepane selfcheck timed out"); }),
                       30000);
    CefRunMessageLoop();
    selfcheck->DestroyHostWindowIfNeeded();
    selfcheck = nullptr;
    CefShutdown();
    const bool ok = result.ok;
    if (!ok)
    {
      if (error)
        *error = result.error.empty() ? "livepane selfcheck failed" : result.error;
    }
    if (summary)
    {
      *summary = result.summary;
    }
    if (out_dir)
    {
      std::string report_text = std::string("livepane_selfcheck=") + (ok ? "PASS" : "FAIL") + "\n";
      if (!result.summary.empty())
      {
        report_text.append("summary=");
        report_text.append(result.summary);
        report_text.push_back('\n');
      }
      if (!result.error.empty())
      {
        report_text.append("error=");
        report_text.append(result.error);
        report_text.push_back('\n');
      }
      std::string write_err;
      WriteFileToString(*out_dir / "livepane_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }


} // namespace aw::runner
