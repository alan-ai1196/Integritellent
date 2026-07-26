#include <windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <system_error>
#include <string>
#include <thread>
#include <vector>

#include "cef-shell/client_app.h"
#include "cef-shell/scheme_handler.h"
#include "cef-shell/win/main_window.h"
#include "include/cef_app.h"
#include "include/cef_command_line.h"
#include "include/cef_sandbox_win.h"
#include "nlohmann/json.hpp"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "util/app_paths.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/hash.h"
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
    return "https://example.com";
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

  std::string PathToUtf8(const std::filesystem::path &path)
  {
    const auto u8 = path.u8string();
    std::string out;
    out.reserve(u8.size());
    for (auto c : u8)
    {
      out.push_back(static_cast<char>(c));
    }
    return out;
  }

  struct SingleInstanceConfig
  {
    std::wstring mutex_name;
    std::wstring pipe_name;
  };

  SingleInstanceConfig BuildSingleInstanceConfig()
  {
    const auto appdata = aw::util::GetAppDataDir();
    const auto hash = aw::util::Sha256Hex(appdata.string());
    const auto suffix = hash.substr(0, 12);
    const auto suffix_w = aw::util::Utf8ToPath(suffix).wstring();
    SingleInstanceConfig cfg;
    cfg.mutex_name = std::wstring(L"Local\\Integritellent-") + suffix_w;
    cfg.pipe_name = std::wstring(L"\\\\.\\pipe\\Integritellent-") + suffix_w;
    return cfg;
  }

  std::string ReadPipePayload(HANDLE pipe)
  {
    std::string out;
    char buffer[4096];
    DWORD bytes_read = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &bytes_read, nullptr))
    {
      if (bytes_read == 0)
      {
        break;
      }
      out.append(buffer, buffer + bytes_read);
      if (out.size() > 16384)
      {
        break;
      }
    }
    return out;
  }

  class SingleInstanceServer
  {
  public:
    explicit SingleInstanceServer(std::wstring pipe_name)
        : pipe_name_(std::move(pipe_name)) {}

    ~SingleInstanceServer() { Stop(); }

    SingleInstanceServer(const SingleInstanceServer &) = delete;
    SingleInstanceServer &operator=(const SingleInstanceServer &) = delete;

    void SetTarget(aw::MainWindow *target) { target_.store(target); }

    void Start()
    {
      running_.store(true);
      thread_ = std::thread([this]()
                            { Run(); });
    }

    void Stop()
    {
      if (running_.exchange(false))
      {
        // Self-connect so a Run() blocked in ConnectNamedPipe wakes up and
        // observes the cleared running_ flag.
        HANDLE pipe = CreateFileW(pipe_name_.c_str(), GENERIC_WRITE, 0, nullptr,
                                  OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE)
        {
          CloseHandle(pipe);
        }
      }
      if (thread_.joinable())
      {
        thread_.join();
      }
    }

  private:
    void Run()
    {
      while (running_.load())
      {
        HANDLE pipe = CreateNamedPipeW(
            pipe_name_.c_str(),
            PIPE_ACCESS_INBOUND,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            4096,
            4096,
            0,
            nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
        {
          Sleep(200);
          continue;
        }

        const BOOL connected =
            ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!connected)
        {
          CloseHandle(pipe);
          continue;
        }

        const std::string payload = ReadPipePayload(pipe);
        CloseHandle(pipe);

        if (payload.empty())
        {
          continue;
        }

        std::string kind;
        std::string url;
        try
        {
          const auto parsed = nlohmann::json::parse(payload);
          kind = parsed.value("kind", "");
          url = parsed.value("url", "");
        }
        catch (...)
        {
          kind = "open-url";
          url = payload;
        }

        auto *target = target_.load();
        if (!target)
        {
          continue;
        }

        if (kind == "open-url" && !url.empty())
        {
          target->EnqueueExternalOpenUrl(url);
        }
        else
        {
          target->EnqueueExternalActivate();
        }
      }
    }

    std::wstring pipe_name_;
    std::atomic<bool> running_{false};
    std::atomic<aw::MainWindow *> target_{nullptr};
    std::thread thread_;
  };

  bool SendSingleInstanceCommand(const SingleInstanceConfig &cfg,
                                 const CefRefPtr<CefCommandLine> &cmd)
  {
    std::string url;
    if (cmd->HasSwitch("url"))
    {
      url = cmd->GetSwitchValue("url").ToString();
    }
    nlohmann::json payload;
    if (!url.empty())
    {
      payload["kind"] = "open-url";
      payload["url"] = url;
    }
    else
    {
      payload["kind"] = "activate";
    }
    const std::string message = payload.dump();

    for (int attempt = 0; attempt < 20; ++attempt)
    {
      if (!WaitNamedPipeW(cfg.pipe_name.c_str(), 200))
      {
        Sleep(50);
        continue;
      }
      HANDLE pipe =
          CreateFileW(cfg.pipe_name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0,
                      nullptr);
      if (pipe == INVALID_HANDLE_VALUE)
      {
        Sleep(50);
        continue;
      }
      DWORD bytes_written = 0;
      const BOOL ok =
          WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), &bytes_written,
                    nullptr);
      FlushFileBuffers(pipe);
      CloseHandle(pipe);
      if (ok)
      {
        spdlog::info("SingleInstance forward ok kind={} url={}",
                     payload.value("kind", ""), payload.value("url", ""));
        return true;
      }
      Sleep(50);
    }
    spdlog::warn("SingleInstance forward failed pipe={}",
                 PathToUtf8(std::filesystem::path(cfg.pipe_name)));
    return false;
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
  const auto instance_cfg = BuildSingleInstanceConfig();
  HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, instance_cfg.mutex_name.c_str());
  if (instance_mutex && GetLastError() == ERROR_ALREADY_EXISTS)
  {
    SendSingleInstanceCommand(instance_cfg, cmd);
    CloseHandle(instance_mutex);
    return 0;
  }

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

  // Register scheme handler factories immediately after CefInitialize, before any browser creation.
  // This ensures the app:// scheme is ready for the UI browser.
  const bool ui_reg = CefRegisterSchemeHandlerFactory("app", "ui",
                                                      new aw::UiSchemeHandlerFactory(ui_dist_dir));
  const bool offline_reg = CefRegisterSchemeHandlerFactory("app", "offline",
                                                           new aw::OfflineSchemeHandlerFactory(aw::util::GetAppDataDir()));
  spdlog::info("Registered custom scheme: app:// (hosts: ui={}, offline={})", ui_reg, offline_reg);

  aw::AppStartupConfig cfg;
  cfg.repo_root = repo_root;
  cfg.ui_dist_dir = ui_dist_dir;
  cfg.initial_url = initial_url;

  spdlog::info("Repo root: {}", PathToUtf8(repo_root));
  spdlog::info("UI root: path={} priority={} portable_ui={}", PathToUtf8(ui_dist_dir),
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

  int app_result = 0;
  {
    // MainWindow (and the single-instance server that points at it) must be
    // destroyed before CefShutdown(): the window still holds CEF references
    // (env_request_contexts_, ui_handler_ -> IpcRouter -> message router) that
    // may not outlive CEF.
    aw::MainWindow main_window(cfg);
    if (!main_window.CreateAndShow())
    {
      spdlog::error("MainWindow::CreateAndShow failed");
      app_result = 1;
    }
    else
    {
      auto single_instance_server =
          std::make_unique<SingleInstanceServer>(instance_cfg.pipe_name);
      single_instance_server->SetTarget(&main_window);
      single_instance_server->Start();
      spdlog::info("SingleInstance server listening pipe={}",
                   PathToUtf8(std::filesystem::path(instance_cfg.pipe_name)));

      CefRunMessageLoop();
      spdlog::info("SHUTDOWN_SEQUENCE_START");
      single_instance_server->SetTarget(nullptr);
      single_instance_server->Stop();

      // Bounded shutdown: stop services with timeout
      const auto shutdown_start = std::chrono::steady_clock::now();
      const auto shutdown_timeout = std::chrono::seconds(5);

      auto check_timeout = [&](const char *stage)
      {
        const auto elapsed = std::chrono::steady_clock::now() - shutdown_start;
        if (elapsed > shutdown_timeout)
        {
          spdlog::warn("SHUTDOWN_TIMEOUT stage={} elapsed_ms={}",
                       stage,
                       std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
          return true;
        }
        return false;
      };

      if (!check_timeout("store_worker"))
      {
        main_window.StopStoreWorker();
      }
      spdlog::info("SHUTDOWN_STORE_WORKER_DONE");
    }
  }

  // Unconditional: skipping CefShutdown leaks the browser process machinery, and
  // logging success without calling it hid exactly that.
  CefShutdown();
  spdlog::info("SHUTDOWN_CEF_DONE");

  if (instance_mutex)
  {
    CloseHandle(instance_mutex);
  }
  spdlog::info("SHUTDOWN_SEQUENCE_COMPLETE");
  return app_result;
}
