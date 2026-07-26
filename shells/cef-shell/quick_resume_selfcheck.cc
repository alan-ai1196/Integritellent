#include "cef-shell/quick_resume_selfcheck.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "cef-shell/runner_browser_window.h"
#include "cef-shell/runner_platform_support.h"
#include "cef-shell/runner_selfcheck_support.h"
#include "cef-shell/runner_tracked_browser_support.h"
#include "cef-shell/scheme_handler.h"
#include "include/cef_parser.h"
#include "runner-common/selfcheck_projection_support.h"
#include "runner-common/runner_support.h"
#include "spdlog/spdlog.h"
#include "store/store_api.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"

namespace aw::runner
{
  using aw::runner::shared::CreateSelfcheckPaneProjection;
  using aw::runner::shared::SelfcheckPaneProjection;

  namespace
  {
    class QuickResumeLambdaTask final : public CefTask
    {
    public:
      explicit QuickResumeLambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(QuickResumeLambdaTask);
    };
  } // namespace

  bool RunQuickResumeSelfcheck(const CefMainArgs &main_args,
                               CefRefPtr<CefApp> app,
                               const std::optional<std::filesystem::path> &out_dir,
                               std::string *report,
                               std::string *error)
  {
    std::filesystem::path base;
    if (!PrepareSelfcheckRunRoot("quick_resume_selfcheck", &base, error))
    {
      return false;
    }
    const auto base_w = base.wstring();

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);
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
    const auto log_path = log_dir / "IntegritellentRunner.log";
    InitLogging(log_path);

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

    const auto html_dir = aw::util::GetAppDataDir() / "quick_resume_selfcheck";
    try
    {
      aw::util::EnsureDir(html_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    const std::string marker = "Quick Resume Selfcheck";
    const auto small_html_path = html_dir / "small.html";
    const auto large_html_path = html_dir / "large.html";
    {
      std::string html;
      html += "<!doctype html><html><head><title>Quick Resume Selfcheck</title>";
      html += "<style>body{margin:0;padding:0;}#pad{height:4000px;}</style>";
      html += "</head><body><h1 id='marker'>";
      html += marker;
      html += "</h1><div id='pad'></div></body></html>";
      std::string err;
      if (!WriteFileToString(small_html_path, html, &err))
      {
        if (error)
          *error = err.empty() ? "failed to write small html" : err;
        return false;
      }
    }
    {
      std::string payload(2 * 1024 * 1024, 'A');
      std::string html;
      html += "<!doctype html><html><head><title>Quick Resume Large</title></head><body>";
      html += "<pre>";
      html += payload;
      html += "</pre></body></html>";
      std::string err;
      if (!WriteFileToString(large_html_path, html, &err))
      {
        if (error)
          *error = err.empty() ? "failed to write large html" : err;
        return false;
      }
    }

    const auto file_url = PathToFileUrl(small_html_path);
    const auto large_url = PathToFileUrl(large_html_path);

    struct QuickIds
    {
      std::string workspace_id;
      std::string tab_id;
      std::string tab_large_id;
      std::string pane_id;
      std::string pane_large_id;
    };

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    QuickIds ids;
    try
    {
      auto future = worker->Post([&file_url, &large_url](aw::store::StoreApi &api)
                                 {
                                   std::string err;
                                   if (!aw::store::SeedWorkspace(api, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
                                   }

                                   aw::store::WorkspaceRow workspace;
                                   if (!api.CreateWorkspace("Quick Resume Selfcheck", std::nullopt, std::nullopt,
                                                            true, &workspace, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "CreateWorkspace failed" : err);
                                   }

                                   SelfcheckPaneProjection pane1;
                                   if (!CreateSelfcheckPaneProjection(api,
                                                                      workspace.workspace_id,
                                                                      "quick_resume_primary",
                                                                      "Quick Resume",
                                                                      file_url,
                                                                      "#0ea5e9",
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
                                   pane1.pane.quick_resume_enabled = true;
                                   pane1.pane.updated_at_ms = NowUnixMs();
                                   if (!api.UpsertDesktopNodeRow(pane1.pane, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow pane1 failed" : err);
                                   }

                                   SelfcheckPaneProjection pane2;
                                   if (!CreateSelfcheckPaneProjection(api,
                                                                      workspace.workspace_id,
                                                                      "quick_resume_large",
                                                                      "Quick Resume Large",
                                                                      large_url,
                                                                      "#f97316",
                                                                      "unloaded",
                                                                      std::nullopt,
                                                                      std::nullopt,
                                                                      48,
                                                                      72,
                                                                      860,
                                                                      580,
                                                                      std::nullopt,
                                                                      false,
                                                                      &pane2,
                                                                      &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 2 failed" : err);
                                   }

                                   QuickIds out;
                                   out.workspace_id = workspace.workspace_id;
                                   out.tab_id = pane1.tab_id;
                                   out.tab_large_id = pane2.tab_id;
                                   out.pane_id = pane1.pane.node_id;
                                   out.pane_large_id = pane2.pane.node_id;
                                   return out;
                                 });
      const auto status = future.wait_for(std::chrono::seconds(10));
      if (status != std::future_status::ready)
      {
        if (error)
          *error = "timeout waiting for workspace seed";
        worker->StopAndJoin();
        return false;
      }
      ids = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }

    CefSettings settings;
    const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, error))
    {
      worker->StopAndJoin();
      return false;
    }

    if (!CefInitialize(main_args, settings, app, nullptr))
    {
      if (error)
        *error = "CefInitialize failed";
      worker->StopAndJoin();
      return false;
    }

    CefRegisterSchemeHandlerFactory("app", "offline",
                                    new aw::OfflineSchemeHandlerFactory(
                                        aw::util::GetAppDataDir()));

    RunnerBrowserHarness browser_harness;
    std::string browser_harness_error;
    if (!browser_harness.CreateHostWindow(1200, 900, &browser_harness_error))
    {
      if (error)
        *error = browser_harness_error;
      CefClearSchemeHandlerFactories();
      worker->StopAndJoin();
      CefShutdown();
      return false;
    }

    BrowserTracker live(/*enable_devtools_client=*/true);
    CefRefPtr<BasicLoadClient> live_client(new BasicLoadClient(&live, browser_harness.lifecycle()));

    std::string report_text;
    bool ok = true;
    std::string failure;

    auto request_quick_resume_shutdown = [&](CefRefPtr<CefBrowser> browser = nullptr)
    {
      browser_harness.RequestShutdownAsync(browser);
    };

    auto request_quick_resume_exit = [&]()
    {
      CefPostDelayedTask(TID_UI, new QuickResumeLambdaTask([]()
                                                           { CefQuitMessageLoop(); }),
                         500);
    };

    auto request_intermediate_close = [&](CefRefPtr<CefBrowser> browser)
    {
      browser_harness.RequestBrowserCloseAsync(browser);
    };

    std::thread orchestrator([&]()
                             {
      spdlog::info("QuickResume: orchestrator start");
      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 1200, 900), live_client, file_url))
      {
        failure = "live browser create failed";
        ok = false;
        request_quick_resume_shutdown();
        return;
      }

      if (!live.WaitForCreated(10000) || !live.WaitForLoaded(15000))
      {
        failure = "live browser failed to load";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: live loaded");

      auto devtools = live.devtools_copy();

      const double target_scroll = 800.0;
      nlohmann::json scroll_params;
      scroll_params["expression"] =
          "(function(){window.scrollTo(0," + std::to_string(target_scroll) +
          ");return {x:window.scrollX,y:window.scrollY,h:document.documentElement.scrollHeight,"
          "vh:window.innerHeight,t:document.title};})()";
      scroll_params["returnByValue"] = true;
      scroll_params["awaitPromise"] = true;
      const auto scroll_resp = RunDevTools(devtools, "Runtime.evaluate", scroll_params, 5000);
      if (!scroll_resp.ok)
      {
        failure = "scroll capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: scroll captured");
      const auto value =
          scroll_resp.payload.value("result", nlohmann::json::object())
              .value("value", nlohmann::json::object());
      const double scroll_x = value.value("x", 0.0);
      const double scroll_y = value.value("y", 0.0);
      const double scroll_h = value.value("h", 0.0);
      const double scroll_vh = value.value("vh", 0.0);
      const std::string page_title = value.value("t", "");
      const double denom = std::max(1.0, scroll_h - scroll_vh);
      const double scroll_ratio = std::clamp(scroll_y / denom, 0.0, 1.0);

      nlohmann::json shot_params;
      shot_params["format"] = "png";
      shot_params["fromSurface"] = true;
      const auto shot_resp =
          RunDevTools(devtools, "Page.captureScreenshot", shot_params, 5000);
      if (!shot_resp.ok)
      {
        failure = "screenshot capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: screenshot captured");
      const auto shot_b64 = shot_resp.payload.value("data", "");
      auto decoded = CefBase64Decode(shot_b64);
      if (!decoded)
      {
        failure = "screenshot decode failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      std::vector<uint8_t> screenshot_bytes;
      screenshot_bytes.resize(decoded->GetSize());
      decoded->GetData(screenshot_bytes.data(), decoded->GetSize(), 0);

      nlohmann::json mhtml_params;
      mhtml_params["format"] = "mhtml";
      const auto mhtml_resp =
          RunDevTools(devtools, "Page.captureSnapshot", mhtml_params, 10000);
      if (!mhtml_resp.ok)
      {
        failure = "mhtml capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto mhtml_data = mhtml_resp.payload.value("data", "");
      if (mhtml_data.empty())
      {
        failure = "mhtml payload empty";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: mhtml captured size_bytes={}", mhtml_data.size());

      const auto workspace_root = aw::util::GetWorkspaceRootPath(ids.workspace_id);
      const auto offline_dir = aw::util::GetWorkspaceOfflineDir(ids.workspace_id);
      const std::string mhtml_rel = std::string("offline/") + ids.tab_id + ".mhtml";
      const std::string screenshot_rel = std::string("offline/") + ids.tab_id + ".png";
      const auto mhtml_path = workspace_root / aw::util::Utf8ToPath(mhtml_rel);
      const auto screenshot_path = workspace_root / aw::util::Utf8ToPath(screenshot_rel);

      try
      {
        aw::util::EnsureDir(offline_dir);
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      std::string write_err;
      if (!aw::util::WriteFileAtomic(screenshot_path, screenshot_bytes, &write_err))
      {
        failure = write_err.empty() ? "failed to write screenshot" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (!aw::util::WriteFileAtomic(mhtml_path, mhtml_data, &write_err))
      {
        failure = write_err.empty() ? "failed to write mhtml" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      std::string mhtml_text;
      if (!ReadFileToString(mhtml_path, &mhtml_text, &write_err))
      {
        failure = write_err.empty() ? "failed to read mhtml" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (mhtml_text.find(marker) == std::string::npos)
      {
        failure = "mhtml missing marker";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      nlohmann::json artifacts = nlohmann::json::object();
      artifacts["mhtml_relpath"] = mhtml_rel;
      artifacts["screenshot_relpath"] = screenshot_rel;
      artifacts["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts["size_bytes"] = static_cast<int64_t>(mhtml_data.size());
      artifacts["digest"] = aw::util::Sha256Hex(mhtml_data);

      nlohmann::json scroll_state = nlohmann::json::object();
      scroll_state["x"] = scroll_x;
      scroll_state["y"] = scroll_y;
      scroll_state["ratio"] = scroll_ratio;
      scroll_state["ts_utc"] = NowIsoUtcForLog();

      std::string stored_scroll;
      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api) -> std::string {
          std::string err;
          auto node = api.GetDesktopNode(ids.pane_id, &err);
          if (!node)
          {
            throw std::runtime_error(err.empty() ? "quick resume node not found" : err);
          }
          node->resume_state = "offline_ready";
          node->offline_artifacts_json = aw::util::DumpCanonical(artifacts);
          node->last_scroll_json = aw::util::DumpCanonical(scroll_state);
          if (!page_title.empty())
          {
            node->title = page_title;
          }
          node->url = file_url;
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err))
          {
            throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          return node->last_scroll_json.value_or(std::string()); });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for tab update";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
        stored_scroll = future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (stored_scroll.empty())
      {
        failure = "scroll state not persisted";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      try
      {
        const auto scroll_json = nlohmann::json::parse(stored_scroll);
        const double stored_y = scroll_json.value("y", 0.0);
        if (std::abs(stored_y - scroll_y) > 80.0)
        {
          failure = "scroll state mismatch";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
      }
      catch (...)
      {
        failure = "scroll state parse failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: tab updated");

      live.ResetLoad();
      CefPostTask(TID_UI, new QuickResumeLambdaTask([&]()
                                                    {
        auto browser = live.browser_copy();
        if (browser)
        {
          browser->GetMainFrame()->LoadURL(large_url);
        }
      }));
      if (!live.WaitForLoaded(15000))
      {
        failure = "large page failed to load";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large page loaded");

      const auto shot_resp2 =
          RunDevTools(devtools, "Page.captureScreenshot", shot_params, 5000);
      if (!shot_resp2.ok)
      {
        failure = "large screenshot capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto shot_b64_2 = shot_resp2.payload.value("data", "");
      auto decoded2 = CefBase64Decode(shot_b64_2);
      if (!decoded2)
      {
        failure = "large screenshot decode failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large screenshot captured");
      std::vector<uint8_t> screenshot_large;
      screenshot_large.resize(decoded2->GetSize());
      decoded2->GetData(screenshot_large.data(), decoded2->GetSize(), 0);

      const auto mhtml_resp2 =
          RunDevTools(devtools, "Page.captureSnapshot", mhtml_params, 10000);
      if (!mhtml_resp2.ok)
      {
        failure = "large mhtml capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto mhtml_large = mhtml_resp2.payload.value("data", "");

      const int max_mhtml_mb = 1;
      const size_t cap_bytes = static_cast<size_t>(max_mhtml_mb) * 1024 * 1024;

      const std::string mhtml_large_rel =
          std::string("offline/") + ids.tab_large_id + ".mhtml";
      const std::string screenshot_large_rel =
          std::string("offline/") + ids.tab_large_id + ".png";
      const auto mhtml_large_path =
          workspace_root / aw::util::Utf8ToPath(mhtml_large_rel);
      const auto screenshot_large_path =
          workspace_root / aw::util::Utf8ToPath(screenshot_large_rel);

      if (!aw::util::WriteFileAtomic(screenshot_large_path, screenshot_large, &write_err))
      {
        failure = write_err.empty() ? "failed to write large screenshot" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large mhtml captured size_bytes={}", mhtml_large.size());

      bool mhtml_large_ok = true;
      if (mhtml_large.size() > cap_bytes)
      {
        mhtml_large_ok = false;
      }
      else
      {
        if (!aw::util::WriteFileAtomic(mhtml_large_path, mhtml_large, &write_err))
        {
          mhtml_large_ok = false;
        }
      }

      nlohmann::json artifacts_large = nlohmann::json::object();
      artifacts_large["mhtml_relpath"] =
          mhtml_large_ok ? nlohmann::json(mhtml_large_rel) : nlohmann::json(nullptr);
      artifacts_large["screenshot_relpath"] = screenshot_large_rel;
      artifacts_large["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts_large["size_bytes"] =
          mhtml_large_ok ? static_cast<int64_t>(mhtml_large.size()) : 0;
      artifacts_large["digest"] =
          mhtml_large_ok ? aw::util::Sha256Hex(mhtml_large) : "";
      if (!mhtml_large_ok)
      {
        artifacts_large["last_error_code"] = "TOO_LARGE";
        artifacts_large["last_error_message"] = "mhtml exceeds size cap";
      }

      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api)
                                   {
          std::string err;
          auto node = api.GetDesktopNode(ids.pane_large_id, &err);
          if (!node)
          {
            throw std::runtime_error(err.empty() ? "large quick resume node not found" : err);
          }
          node->resume_state = mhtml_large_ok ? "offline_ready" : "offline_unavailable";
          node->offline_artifacts_json = aw::util::DumpCanonical(artifacts_large);
          node->url = large_url;
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err))
          {
            throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          return true; });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for large tab update";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
        future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large tab updated mhtml_ok={}", mhtml_large_ok ? "true" : "false");

      request_intermediate_close(live.browser_copy());
      live.WaitForClosed(8000);
      spdlog::info("QuickResume: live closed");
      devtools = nullptr;
      live.ReleaseRefs();
      live_client = nullptr;

      BrowserTracker preview;
      CefRefPtr<OfflinePreviewClient> preview_client(new OfflinePreviewClient(&preview, browser_harness.lifecycle()));

      const std::string preview_url =
          "app://offline/" + ids.workspace_id + "/preview/" + ids.tab_id +
          "?y=" + std::to_string(scroll_y) +
          "&ratio=" + std::to_string(scroll_ratio);

      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 1200, 900), preview_client, preview_url))
      {
        failure = "offline preview create failed";
        ok = false;
        request_quick_resume_shutdown();
        return;
      }

      if (!preview.WaitForCreated(10000) || !preview.WaitForLoaded(10000))
      {
        failure = "offline preview failed to load";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: preview loaded");

      const std::string preview_needle =
          "file=offline\\" + ids.tab_id + ".mhtml status=200";
      if (!WaitForLogSubstring(log_path, preview_needle, 5000))
      {
        failure = "offline preview did not load mhtml";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: preview mhtml served");

      preview_client->ResetBlocked();
      CefPostTask(TID_UI, new QuickResumeLambdaTask([&]()
                                                    {
        auto browser = preview.browser_copy();
        if (browser)
        {
          browser->GetMainFrame()->LoadURL("http://example.com/blocked");
        }
      }));
      const auto block_deadline = NowUnixMs() + 2000;
      while (NowUnixMs() < block_deadline)
      {
        if (preview_client->blocked_http())
        {
          break;
        }
        Sleep(50);
      }
      if (!preview_client->blocked_http())
      {
        failure = "offline preview allowed http navigation";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: offline navigation blocked");

      request_intermediate_close(preview.browser_copy());
      preview.WaitForClosed(8000);
      spdlog::info("QuickResume: preview closed");
      preview.ReleaseRefs();
      preview_client = nullptr;

      const bool mhtml_exists = std::filesystem::exists(mhtml_path);
      const bool screenshot_exists = std::filesystem::exists(screenshot_path);
      const bool mhtml_large_exists = std::filesystem::exists(mhtml_large_path);
      const bool screenshot_large_exists = std::filesystem::exists(screenshot_large_path);
      nlohmann::json node_state = nlohmann::json::object();

      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api)
                                   {
          std::string err;
          auto quick_node = api.GetDesktopNode(ids.pane_id, &err);
          if (!quick_node)
          {
            throw std::runtime_error(err.empty() ? "quick resume node missing" : err);
          }
          auto default_node = api.GetDesktopNode(ids.pane_large_id, &err);
          if (!default_node)
          {
            throw std::runtime_error(err.empty() ? "default node missing" : err);
          }
          nlohmann::json state = nlohmann::json::object();
          state["quick_resume_enabled"] = quick_node->quick_resume_enabled;
          state["quick_resume_resume_state"] =
              quick_node->resume_state.value_or("");
          state["quick_resume_has_offline"] =
              quick_node->offline_artifacts_json.has_value();
          state["default_resume_enabled"] = default_node->quick_resume_enabled;
          state["default_resume_state"] = default_node->resume_state.value_or("");
          return state; });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for quick resume node verification";
          ok = false;
          request_quick_resume_exit();
          return;
        }
        node_state = future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_exit();
        return;
      }

      if (!node_state.value("quick_resume_enabled", false))
      {
        failure = "quick resume pane should be enabled";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("quick_resume_resume_state", "") != "offline_ready")
      {
        failure = "quick resume pane did not persist offline_ready state actual=" +
                  node_state.value("quick_resume_resume_state", std::string());
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (!node_state.value("quick_resume_has_offline", false))
      {
        failure = "quick resume pane missing offline artifacts";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("default_resume_enabled", true))
      {
        failure = "default pane should have quick resume disabled";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("default_resume_state", "") != "offline_unavailable")
      {
        failure = "non quick-resume pane should persist offline_unavailable actual=" +
                  node_state.value("default_resume_state", std::string());
        ok = false;
        request_quick_resume_exit();
        return;
      }

      report_text += "quick_resume_selfcheck=";
      report_text += ok ? "PASS\n" : "FAIL\n";
      report_text += "workspace_id=" + ids.workspace_id + "\n";
      report_text += "tab_id=" + ids.tab_id + "\n";
      report_text += "tab_large_id=" + ids.tab_large_id + "\n";
      report_text += "pane_id=" + ids.pane_id + "\n";
      report_text += "pane_large_id=" + ids.pane_large_id + "\n";
      report_text += "offline_mhtml=" + mhtml_path.string() + "\n";
      report_text += "offline_png=" + screenshot_path.string() + "\n";
      report_text += "offline_large_png=" + screenshot_large_path.string() + "\n";
      report_text += std::string("mhtml_exists=") + (mhtml_exists ? "true" : "false") + "\n";
      report_text += std::string("png_exists=") + (screenshot_exists ? "true" : "false") + "\n";
      report_text += std::string("mhtml_large_exists=") +
                     (mhtml_large_exists ? "true" : "false") + "\n";
      report_text += std::string("png_large_exists=") +
                     (screenshot_large_exists ? "true" : "false") + "\n";
      report_text += std::string("quick_resume_enabled=") +
                     (node_state.value("quick_resume_enabled", false) ? "true" : "false") + "\n";
      report_text += "quick_resume_state=" +
                     node_state.value("quick_resume_resume_state", std::string()) + "\n";
      report_text += std::string("quick_resume_has_offline=") +
                     (node_state.value("quick_resume_has_offline", false) ? "true" : "false") +
                     "\n";
      report_text += std::string("default_resume_enabled=") +
                     (node_state.value("default_resume_enabled", false) ? "true" : "false") + "\n";
      report_text += "default_resume_state=" +
                     node_state.value("default_resume_state", std::string()) + "\n";

      request_quick_resume_exit();
      spdlog::info("QuickResume: orchestrator end ok={}", ok ? "true" : "false"); });

    spdlog::info("QuickResume: message loop start");
    CefRunMessageLoop();
    spdlog::info("QuickResume: message loop exit");
    orchestrator.join();
    browser_harness.DestroyHostWindowIfNeeded();
    CefClearSchemeHandlerFactories();
    worker->StopAndJoin();
    CefShutdown();

    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      std::string write_err;
      aw::util::EnsureDir(*out_dir);
      WriteFileToString(*out_dir / "quick_resume_selfcheck.txt", report_text, &write_err);
    }
    if (!ok)
    {
      if (error)
        *error = failure.empty() ? "quick resume selfcheck failed" : failure;
      return false;
    }
    if (!failure.empty())
    {
      if (error)
        *error = failure;
      return false;
    }
    return true;
  }

} // namespace aw::runner
