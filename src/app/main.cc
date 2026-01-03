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
#include "util/fs.h"

namespace
{

  bool LooksLikeRepoRoot(const std::filesystem::path &candidate)
  {
    std::error_code ec;
    if (!std::filesystem::exists(candidate / "CMakeLists.txt", ec) || ec)
    {
      return false;
    }
    if (!std::filesystem::exists(candidate / "apps" / "ui" / "package.json", ec) || ec)
    {
      return false;
    }
    return true;
  }

  std::optional<std::filesystem::path> TryFindRepoRootUpwards(std::filesystem::path start)
  {
    std::error_code ec;
    start = std::filesystem::weakly_canonical(start, ec);
    if (ec)
    {
      // Fall back to original if canonicalization fails.
      ec.clear();
    }

    // Walk upwards until we hit filesystem root.
    for (auto cur = start; !cur.empty();)
    {
      if (LooksLikeRepoRoot(cur))
      {
        return cur;
      }
      const auto parent = cur.parent_path();
      if (parent == cur)
      {
        break;
      }
      cur = parent;
    }
    return std::nullopt;
  }

  std::filesystem::path ResolveRepoRootFromArg(const CefRefPtr<CefCommandLine> &cmd)
  {
    const auto root = cmd->GetSwitchValue("root");
    if (!root.empty())
    {
      return aw::util::Utf8ToPath(root.ToString());
    }

    // Dev-friendly auto-detection:
    // Users often launch the exe from out/build/bin/<Config>, which would otherwise
    // make current_path() point inside the build tree and break apps/ui/dist lookup.
    const auto cwd = std::filesystem::current_path();
    if (auto found = TryFindRepoRootUpwards(cwd))
    {
      return *found;
    }

    try
    {
      const auto exe_dir = aw::util::GetExeDir();
      if (auto found = TryFindRepoRootUpwards(exe_dir))
      {
        return *found;
      }
    }
    catch (...)
    {
    }

    return cwd;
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
  auto ui_dist_dir = repo_root / "apps" / "ui" / "dist";
  std::error_code ui_ec;
  if (!std::filesystem::exists(ui_dist_dir, ui_ec) || ui_ec)
  {
    ui_ec.clear();
    const auto packaged_ui = repo_root / "ui";
    if (std::filesystem::exists(packaged_ui, ui_ec) && !ui_ec)
    {
      ui_dist_dir = packaged_ui;
    }
    else
    {
      try
      {
        const auto exe_dir = aw::util::GetExeDir();
        const auto exe_ui = exe_dir / "ui";
        if (std::filesystem::exists(exe_ui, ui_ec) && !ui_ec)
        {
          ui_dist_dir = exe_ui;
        }
      }
      catch (...)
      {
      }
    }
  }
  const auto initial_url = ResolveInitialUrlFromArg(cmd);

  CefSettings settings;
  settings.no_sandbox = 1;
  settings.windowless_rendering_enabled = 0;
  settings.command_line_args_disabled = 0;

  try
  {
    const auto exe_dir = aw::util::GetExeDir();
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
