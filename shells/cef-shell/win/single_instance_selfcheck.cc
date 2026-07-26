#include "cef-shell/win/single_instance_selfcheck.h"

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "cef-shell/runner_platform_support.h"
#include "store/store_api.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace aw::shells::cef
{
  namespace
  {
    int64_t NowUnixMsLocal()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    struct ScopedEnvVar
    {
      ScopedEnvVar(const wchar_t *name, const std::wstring &value) : name_(name)
      {
        char *current = nullptr;
        size_t current_len = 0;
        std::string narrow_name;
        for (const wchar_t *cursor = name; *cursor != 0; ++cursor)
        {
          narrow_name.push_back(static_cast<char>(*cursor));
        }
        if (_dupenv_s(&current, &current_len, narrow_name.c_str()) == 0 && current)
        {
          had_old_ = true;
          old_value_ = current;
          free(current);
        }
        _wputenv_s(name, value.c_str());
      }

      ~ScopedEnvVar()
      {
        _wputenv_s(name_, had_old_ ? std::wstring(old_value_.begin(), old_value_.end()).c_str() : L"");
      }

      const wchar_t *name_;
      bool had_old_ = false;
      std::string old_value_;
    };

    bool WriteTextFile(const std::filesystem::path &path,
                       const std::string &data,
                       std::string *error)
    {
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
        {
          *error = "failed to open report file";
        }
        return false;
      }
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      return static_cast<bool>(out);
    }
  } // namespace

  bool RunSingleInstanceSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    const auto run_id =
        "single_instance_selfcheck_" + std::to_string(::GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMsLocal());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);
    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    try
    {
      aw::util::EnsureDir(log_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    const auto log_path = log_dir / "IntegritellentRunner.log";
    aw::runner::InitLogging(log_path);

    const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
    auto app_exe = aw::runner::ResolveExecutablePath(exe_dir / "Integritellent.exe");
    if (!app_exe)
    {
      app_exe = aw::runner::ResolveExecutablePath(exe_dir / "AgenticWorkspace.exe");
    }
    if (!app_exe)
    {
      if (error)
      {
        *error = "app executable not found";
      }
      return false;
    }

    struct ProcessHandle
    {
      HANDLE process = nullptr;
      HANDLE job = nullptr;
      DWORD pid = 0;

      ProcessHandle() = default;
      ProcessHandle(const ProcessHandle &) = delete;
      ProcessHandle &operator=(const ProcessHandle &) = delete;

      // Guarantees process/job handles are released on every exit path
      // (including throws); the manual Stop() calls become harmless no-ops.
      ~ProcessHandle() { Stop(); }

      bool Start(const std::filesystem::path &exe,
                 const std::vector<std::wstring> &args,
                 const std::filesystem::path &workdir,
                 std::string *error_out)
      {
        std::vector<std::wstring> argv;
        argv.push_back(exe.wstring());
        argv.insert(argv.end(), args.begin(), args.end());
        auto cmdline = aw::runner::JoinCommandLine(argv);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const DWORD flags = CREATE_NEW_PROCESS_GROUP;
        const BOOL ok = CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                                       flags, nullptr, workdir.wstring().c_str(), &si, &pi);
        if (!ok)
        {
          if (error_out)
          {
            *error_out = "CreateProcess failed (" + std::to_string(GetLastError()) + ")";
          }
          return false;
        }
        process = pi.hProcess;
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread);

        job = CreateJobObjectW(nullptr, nullptr);
        if (job)
        {
          JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
          info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
          SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
          AssignProcessToJobObject(job, process);
        }
        return true;
      }

      bool WaitForExit(int timeout_ms, DWORD *exit_code_out)
      {
        if (!process)
        {
          return false;
        }
        const DWORD wait = WaitForSingleObject(process, timeout_ms);
        if (wait != WAIT_OBJECT_0)
        {
          return false;
        }
        DWORD exit_code = 0;
        if (!GetExitCodeProcess(process, &exit_code))
        {
          return false;
        }
        if (exit_code_out)
        {
          *exit_code_out = exit_code;
        }
        return true;
      }

      void Stop()
      {
        if (!process)
        {
          return;
        }
        DWORD exit_code = 0;
        if (GetExitCodeProcess(process, &exit_code) && exit_code == STILL_ACTIVE)
        {
          TerminateProcess(process, 1);
          WaitForSingleObject(process, 2000);
        }
        CloseHandle(process);
        process = nullptr;
        if (job)
        {
          CloseHandle(job);
          job = nullptr;
        }
      }
    };

    ProcessHandle primary;
    if (!primary.Start(*app_exe, {}, exe_dir, error))
    {
      return false;
    }

    const wchar_t kClassName[] = L"IntegritellentMainWindow";
    int window_count = 0;
    if (!aw::runner::WaitForWindowCount(kClassName, 1, 10000, &window_count))
    {
      primary.Stop();
      if (error)
      {
        *error = "primary window not detected";
      }
      return false;
    }

    const auto app_log_path = log_dir / "Integritellent.log";
    if (!aw::runner::WaitForLogSubstring(app_log_path, "SingleInstance server listening", 10000))
    {
      primary.Stop();
      if (error)
      {
        *error = "single-instance server did not start";
      }
      return false;
    }

    const std::string target_url = "http://example.com/single-instance-selfcheck";
    std::vector<std::wstring> secondary_args;
    secondary_args.push_back(std::wstring(L"--url=") + std::wstring(target_url.begin(), target_url.end()));

    ProcessHandle secondary;
    if (!secondary.Start(*app_exe, secondary_args, exe_dir, error))
    {
      primary.Stop();
      return false;
    }

    DWORD secondary_exit = 0;
    if (!secondary.WaitForExit(4000, &secondary_exit))
    {
      secondary.Stop();
      primary.Stop();
      if (error)
      {
        *error = "second instance did not exit";
      }
      return false;
    }

    const int window_after = aw::runner::CountWindowsByClassName(kClassName);
    if (window_after > window_count)
    {
      primary.Stop();
      if (error)
      {
        *error = "additional window detected";
      }
      return false;
    }

    if (!aw::runner::WaitForLogSubstring(app_log_path, "SingleInstance received open-url", 5000))
    {
      primary.Stop();
      if (error)
      {
        *error = "forwarded url not received";
      }
      return false;
    }

    bool url_seen = false;
    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    const auto deadline = NowUnixMsLocal() + 5000;
    while (NowUnixMsLocal() < deadline)
    {
      auto future = worker->Post([&target_url](aw::store::StoreApi &api)
                                 {
                                   std::string err;
                                   std::vector<aw::store::WorkspaceRow> workspaces;
                                   if (!api.ListWorkspaces(&workspaces, &err))
                                   {
                                     throw std::runtime_error(err.empty() ? "ListWorkspaces failed" : err);
                                   }
                                   for (const auto &ws : workspaces)
                                   {
                                     std::vector<aw::store::DesktopNodeRow> nodes;
                                     if (!api.ListDesktopNodes(ws.workspace_id, &nodes, &err))
                                     {
                                       continue;
                                     }
                                     for (const auto &node : nodes)
                                     {
                                       if (node.node_type == "pane" &&
                                           node.url &&
                                           *node.url == target_url)
                                       {
                                         return true;
                                       }
                                     }
                                   }
                                   return false;
                                 });
      try
      {
        if (future.get())
        {
          url_seen = true;
          break;
        }
      }
      catch (...)
      {
      }
      Sleep(200);
    }
    worker->StopAndJoin();

    primary.Stop();

    std::vector<std::string> lines;
    lines.push_back(std::string("single_instance_selfcheck=") + (url_seen ? "PASS" : "FAIL"));
    lines.push_back(std::string("app_exe=") + app_exe->string());
    lines.push_back("window_count=" + std::to_string(window_count));
    lines.push_back("window_after=" + std::to_string(window_after));
    lines.push_back(std::string("url_seen=") + (url_seen ? "true" : "false"));
    lines.push_back("log_path=" + app_log_path.string());
    std::string report_text;
    for (const auto &line : lines)
    {
      report_text.append(line);
      report_text.push_back('\n');
    }

    if (report)
    {
      *report = report_text;
    }
    std::string write_err;
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
      }
      catch (const std::exception &e)
      {
        write_err = e.what();
      }
      if (write_err.empty() &&
          !WriteTextFile(*out_dir / "single_instance_selfcheck.txt", report_text,
                         &write_err) &&
          write_err.empty())
      {
        write_err = "failed to write report file";
      }
    }
    if (!url_seen)
    {
      if (error)
      {
        *error = "url not recorded in workspace";
      }
      return false;
    }
    if (!write_err.empty())
    {
      if (error)
      {
        *error = "report write failed: " + write_err;
      }
      return false;
    }
    return true;
  }

} // namespace aw::shells::cef
