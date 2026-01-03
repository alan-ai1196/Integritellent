#include <windows.h>

#include <filesystem>
#include <system_error>
#include <string>

#include "app/cef/client_app.h"
#include "app/win/main_window.h"
#include "include/cef_app.h"
#include "include/cef_command_line.h"
#include "include/cef_sandbox_win.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "util/app_paths.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace
{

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

    const auto log_dir = aw::util::GetLogsDirPath();
    aw::util::EnsureDir(log_dir);
    const auto log_path = log_dir / "Integritellent.log";
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(
        log_path.string(), /*truncate=*/false));

    auto logger = std::make_shared<spdlog::logger>("aw", sinks.begin(), sinks.end());
    spdlog::set_default_logger(std::move(logger));
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
    aw::util::LogAppDataMigrationStatus();

    // Required observability: print all key runtime paths (absolute) once at startup.
    aw::util::LogStartupPaths();

    // First-run friendliness: ensure the actions log exists so LogIndexer doesn't
    // enter an ERROR loop before any actions are written.
    const auto actions_log = aw::util::GetActionsLogPath();
    std::error_code ec;
    const bool existed = std::filesystem::exists(actions_log, ec) && !ec;
    if (!existed)
    {
      std::string err;
      if (aw::util::EnsureActionsLogExists(actions_log, &err))
      {
        spdlog::warn("ACTIONS_LOG_MISSING_CREATED path={}", actions_log.string());
      }
      else
      {
        spdlog::warn("ACTIONS_LOG_BOOTSTRAP_FAILED path={} error={}", actions_log.string(), err);
      }
    }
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

  const auto repo_root = aw::util::GetRepoRootDir();
  const auto ui_resolution = aw::util::GetUiRootResolution();
  const auto ui_dist_dir = ui_resolution.path;
  const auto initial_url = ResolveInitialUrlFromArg(cmd);

  CefSettings settings;
  settings.no_sandbox = 1;
  settings.windowless_rendering_enabled = 0;
  settings.command_line_args_disabled = 0;

  try
  {
    const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
    CefString(&settings.resources_dir_path) = exe_dir.wstring();
    const auto locales_dir = exe_dir / "locales";
    if (std::filesystem::exists(locales_dir))
    {
      CefString(&settings.locales_dir_path) = locales_dir.wstring();
    }
  }
  catch (...)
  {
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
  spdlog::info("UI root: path={} priority={} portable_ui={}", ui_dist_dir.string(),
               aw::util::UiRootPriorityLabel(ui_resolution.priority),
               ui_resolution.portable_ui ? "true" : "false");
  spdlog::info("Web URL:   {}", initial_url);
  // AppData root (and other paths) are logged in InitLogging() via LogStartupPaths().

  const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
  std::error_code version_ec;
  const bool portable_marker =
      std::filesystem::exists(exe_dir / "VERSION", version_ec) && !version_ec;
  if (portable_marker && ui_resolution.priority == aw::util::UiRootPriority::kP4)
  {
    spdlog::warn("PORTABLE_UI_LEAKAGE_DETECTED");
  }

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
