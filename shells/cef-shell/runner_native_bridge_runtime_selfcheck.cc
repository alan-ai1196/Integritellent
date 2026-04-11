#include "cef-shell/runner_native_bridge_runtime_selfcheck.h"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <utility>

#include "cef-shell/message_names.h"
#include "cef-shell/runner_browser_window.h"
#include "cef-shell/runner_cef_app.h"
#include "cef-shell/runner_selfcheck_support.h"
#include "cef-shell/runner_tracked_browser_support.h"
#include "include/cef_process_message.h"
#include "include/cef_task.h"
#include "util/fs.h"

namespace aw::runner
{
  namespace
  {
    class NativeBridgeLambdaTask final : public CefTask
    {
    public:
      explicit NativeBridgeLambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(NativeBridgeLambdaTask);
    };
  } // namespace

  bool RunNativeBridgeDispatchRuntimeSelfcheck(std::vector<std::string> *lines)
  {
    if (!lines)
    {
      return false;
    }

    std::filesystem::path base;
    std::string run_root_error;
    if (!PrepareSelfcheckRunRoot("native_bridge_dispatch_selfcheck", &base,
                                 &run_root_error))
    {
      lines->push_back(std::string("error=native_bridge_tempdir_failed:") + run_root_error);
      return false;
    }
    const auto html_path = base / "native_bridge_dispatch_selfcheck.html";
    const auto cache_dir = base / "cef_cache";
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(cache_dir);
    }
    catch (const std::exception &e)
    {
      lines->push_back(std::string("error=native_bridge_tempdir_failed:") + e.what());
      return false;
    }

    const std::string html = R"HTML(<!doctype html>
<html>
  <head><meta charset="utf-8"><title>native-bridge-bootstrap</title></head>
  <body>
    <script>
      window.addEventListener('DOMContentLoaded', () => {
        if (!window.nativeBridge || typeof window.nativeBridge.subscribe !== 'function') {
          document.title = 'native-bridge-missing';
          return;
        }
        window.nativeBridge.subscribe((message) => {
          if (message && message.type === 'native-selfcheck') {
            document.title = `native-bridge-ok:${message.payload?.value ?? 'missing'}`;
          }
        });
        document.title = 'native-bridge-ready';
      });
    </script>
  </body>
</html>)HTML";
    std::string write_err;
    if (!WriteFileToString(html_path, html, &write_err))
    {
      lines->push_back("error=native_bridge_write_ui_failed:" + write_err);
      return false;
    }
    const auto file_url = PathToFileUrl(html_path);

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    CefSettings settings;
    std::string settings_error;
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, &settings_error))
    {
      lines->push_back(std::string("error=native_bridge_cef_settings_failed:") + settings_error);
      return false;
    }

    CefRefPtr<CefApp> app(new RunnerCefApp());
    if (!CefInitialize(CefMainArgs(GetModuleHandleW(nullptr)), settings, app, nullptr))
    {
      lines->push_back("error=native_bridge_cef_initialize_failed");
      return false;
    }

    RunnerBrowserHarness browser_harness;
    std::string browser_harness_error;
    if (!browser_harness.CreateHostWindow(800, 600, &browser_harness_error))
    {
      lines->push_back("error=" + browser_harness_error);
      CefShutdown();
      return false;
    }

    BrowserTracker tracker;
    CefRefPtr<RunnerTrackedBrowserClient> client(
        new RunnerTrackedBrowserClient(&tracker, "runner.native_bridge_runtime",
                                       browser_harness.lifecycle()));
    bool runtime_ok = true;
    std::string runtime_error;

    auto request_runtime_shutdown = [&](CefRefPtr<CefBrowser> browser = nullptr)
    {
      browser_harness.RequestShutdownAsync(browser);
    };

    std::thread orchestrator([&]()
                             {
      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 800, 600), client, file_url))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_create_failed";
        browser_harness.RequestShutdownAsync();
        return;
      }

      if (!tracker.WaitForCreated(10000) || !tracker.WaitForLoaded(15000) ||
          !tracker.WaitForTitle("native-bridge-ready", 10000))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_failed_to_load";
        request_runtime_shutdown(tracker.browser_copy());
        return;
      }

      auto browser = tracker.browser_copy();
      if (!browser)
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_missing";
        request_runtime_shutdown();
        return;
      }

      CefPostTask(TID_UI, new NativeBridgeLambdaTask([browser]()
                                                     {
        auto frame = browser->GetMainFrame();
        if (!frame)
        {
          return;
        }
        auto message = CefProcessMessage::Create(aw::cefipc::kUiEventMessageName);
        auto args = message->GetArgumentList();
        args->SetString(0, "native-selfcheck");
        args->SetString(1, R"({"value":42})");
        frame->SendProcessMessage(PID_RENDERER, message);
      }));

      if (!tracker.WaitForTitle("native-bridge-ok:42", 10000))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_title_not_observed";
      }

      request_runtime_shutdown(browser);
      tracker.WaitForClosed(10000); });

    CefRunMessageLoop();
    orchestrator.join();
    tracker.ReleaseRefs();
    client = nullptr;
    browser_harness.DestroyHostWindowIfNeeded();
    CefShutdown();

    if (!runtime_ok)
    {
      lines->push_back("error=" + runtime_error);
      return false;
    }

    lines->push_back("browser_renderer_dispatch_runtime=true");
    return true;
  }

} // namespace aw::runner
