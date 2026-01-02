#include <windows.h>

#include <filesystem>
#include <string>

#include "app/cef/client_app.h"
#include "app/win/main_window.h"
#include "include/cef_app.h"
#include "include/cef_command_line.h"
#include "include/cef_sandbox_win.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"

namespace
{

  std::filesystem::path ResolveRepoRootFromArg(const CefRefPtr<CefCommandLine> &cmd)
  {
    const auto root = cmd->GetSwitchValue("root");
    if (!root.empty())
    {
      return aw::util::Utf8ToPath(root.ToString());
    }
    return std::filesystem::current_path();
  }

  std::string ResolveInitialUrlFromArg(const CefRefPtr<CefCommandLine> &cmd)
  {
    const auto url = cmd->GetSwitchValue("url");
    if (!url.empty())
    {
      return url.ToString();
    }
    return "http://localhost:5174/?v=v1";
  }

  void InitLogging()
  {
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());

    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    aw::util::EnsureDir(log_dir);
    const auto log_path = log_dir / "Integritellent.log";
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(
        log_path.string(), /*truncate=*/false));

    auto logger = std::make_shared<spdlog::logger>("aw", sinks.begin(), sinks.end());
    spdlog::set_default_logger(std::move(logger));
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
  }

} // namespace

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int)
{
  // Note: CefEnableHighDPISupport() was removed in newer CEF versions.
  // High DPI is now handled automatically by CEF/Chromium.
  // For explicit control, set the DPI awareness in the app manifest or use SetProcessDpiAwarenessContext.
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  InitLogging();

  CefMainArgs main_args(hInstance);
  CefRefPtr<aw::ClientApp> app(new aw::ClientApp());

  const int exit_code = CefExecuteProcess(main_args, app, nullptr);
  if (exit_code >= 0)
  {
    return exit_code;
  }

  auto cmd = CefCommandLine::CreateCommandLine();
  cmd->InitFromString(::GetCommandLineW());

  const auto repo_root = ResolveRepoRootFromArg(cmd);
  const auto ui_dist_dir = repo_root / "apps" / "ui" / "dist";
  const auto initial_url = ResolveInitialUrlFromArg(cmd);

  CefSettings settings;
  settings.no_sandbox = 1;
  settings.windowless_rendering_enabled = 0;
  settings.command_line_args_disabled = 0;

  try {
    const auto exe_dir = aw::util::GetExeDir();
    CefString(&settings.resources_dir_path) = exe_dir.wstring();
    const auto locales_dir = exe_dir / "locales";
    if (std::filesystem::exists(locales_dir)) {
      CefString(&settings.locales_dir_path) = locales_dir.wstring();
    }
  } catch (...) {
  }

  const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
  aw::util::EnsureDir(cache_dir);
  CefString(&settings.cache_path) = cache_dir.wstring();

  if (!CefInitialize(main_args, settings, app, nullptr))
  {
    spdlog::error("CefInitialize failed");
    return 1;
  }

  aw::AppStartupConfig cfg;
  cfg.repo_root = repo_root;
  cfg.ui_dist_dir = ui_dist_dir;
  cfg.initial_url = initial_url;

  spdlog::info("Repo root: {}", repo_root.string());
  spdlog::info("UI dist:   {}", ui_dist_dir.string());
  spdlog::info("Web URL:   {}", initial_url);

  aw::MainWindow main_window(cfg);
  if (!main_window.CreateAndShow())
  {
    spdlog::error("MainWindow::CreateAndShow failed");
    CefShutdown();
    return 1;
  }

  CefRunMessageLoop();
  main_window.StopStoreWorker();
  CefShutdown();
  return 0;
}
