#include "cef-shell/runner_platform_support.h"

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace aw::runner
{
  namespace
  {
    int64_t NowUnixMsLocal()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    bool ReadTextFile(const std::filesystem::path &path, std::string *out, std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "output is null";
        }
        return false;
      }

      std::ifstream in(path, std::ios::in | std::ios::binary);
      if (!in.is_open())
      {
        if (error)
        {
          *error = "failed to read: " + path.string();
        }
        return false;
      }

      out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
      return true;
    }
  } // namespace

  void InitLogging(const std::filesystem::path &log_path)
  {
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(log_path.string(),
                                                                        /*truncate=*/false));
    auto logger = std::make_shared<spdlog::logger>("aw", sinks.begin(), sinks.end());
    spdlog::set_default_logger(std::move(logger));
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
    aw::util::LogAppDataMigrationStatus();
  }

  std::wstring QuoteArg(const std::wstring &arg)
  {
    if (arg.find_first_of(L" \t\"") == std::wstring::npos)
    {
      return arg;
    }
    std::wstring out;
    out.push_back(L'"');
    int backslashes = 0;
    for (wchar_t c : arg)
    {
      if (c == L'\\')
      {
        backslashes++;
        continue;
      }
      if (c == L'"')
      {
        out.append(backslashes * 2 + 1, L'\\');
        out.push_back(L'"');
        backslashes = 0;
        continue;
      }
      if (backslashes > 0)
      {
        out.append(backslashes, L'\\');
        backslashes = 0;
      }
      out.push_back(c);
    }
    if (backslashes > 0)
    {
      out.append(backslashes * 2, L'\\');
    }
    out.push_back(L'"');
    return out;
  }

  std::wstring JoinCommandLine(const std::vector<std::wstring> &args)
  {
    std::wstring out;
    bool first = true;
    for (const auto &arg : args)
    {
      if (!first)
      {
        out.push_back(L' ');
      }
      first = false;
      out.append(QuoteArg(arg));
    }
    return out;
  }

  std::optional<std::filesystem::path> ResolveExecutablePath(const std::filesystem::path &exe)
  {
    if (exe.empty())
    {
      return std::nullopt;
    }
    std::error_code ec;
    if (exe.has_parent_path() || exe.has_extension())
    {
      if (std::filesystem::exists(exe, ec))
      {
        return exe;
      }
    }

    auto try_search = [&](const wchar_t *ext) -> std::optional<std::filesystem::path>
    {
      wchar_t buffer[MAX_PATH] = {};
      const std::wstring exe_name = exe.wstring();
      const DWORD len = SearchPathW(nullptr, exe_name.c_str(), ext, MAX_PATH, buffer, nullptr);
      if (len > 0 && len < MAX_PATH)
      {
        return std::filesystem::path(buffer);
      }
      return std::nullopt;
    };

    if (!exe.has_extension())
    {
      const wchar_t *exts[] = {L".exe", L".cmd", L".bat"};
      for (const auto *ext : exts)
      {
        if (auto found = try_search(ext))
        {
          return found;
        }
      }
    }
    if (auto found = try_search(nullptr))
    {
      return found;
    }
    return std::nullopt;
  }

  int CountWindowsByClassName(const wchar_t *class_name)
  {
    struct Counter
    {
      const wchar_t *target = nullptr;
      int count = 0;
    } counter;
    counter.target = class_name;

    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL
        {
          auto *ctx = reinterpret_cast<Counter *>(lparam);
          wchar_t buffer[256] = {};
          if (GetClassNameW(hwnd, buffer, static_cast<int>(std::size(buffer))) > 0)
          {
            if (wcscmp(buffer, ctx->target) == 0)
            {
              ctx->count++;
            }
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&counter));
    return counter.count;
  }

  bool WaitForWindowCount(const wchar_t *class_name,
                          int min_count,
                          int timeout_ms,
                          int *out_count)
  {
    const auto deadline = NowUnixMsLocal() + timeout_ms;
    int count = 0;
    while (NowUnixMsLocal() < deadline)
    {
      count = CountWindowsByClassName(class_name);
      if (count >= min_count)
      {
        if (out_count)
        {
          *out_count = count;
        }
        return true;
      }
      Sleep(100);
    }
    if (out_count)
    {
      *out_count = count;
    }
    return false;
  }

  bool WaitForLogSubstring(const std::filesystem::path &path,
                           const std::string &needle,
                           int timeout_ms)
  {
    const auto deadline = NowUnixMsLocal() + timeout_ms;
    std::string text;
    while (NowUnixMsLocal() < deadline)
    {
      std::string err;
      if (ReadTextFile(path, &text, &err))
      {
        if (text.find(needle) != std::string::npos)
        {
          return true;
        }
      }
      Sleep(200);
    }
    return false;
  }

} // namespace aw::runner
