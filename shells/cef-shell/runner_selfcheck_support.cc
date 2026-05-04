#include "cef-shell/runner_selfcheck_support.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <optional>
#include <string>

#include "runner-common/runner_support.h"
#include "util/fs.h"
#include "util/runtime_paths.h"
#include "util/time_utils.h"

namespace aw::runner
{
  namespace
  {
    std::optional<std::wstring> ReadCrtEnvVar(const std::wstring &name)
    {
      wchar_t *value = nullptr;
      size_t value_len = 0;
      if (_wdupenv_s(&value, &value_len, name.c_str()) != 0 || !value)
      {
        return std::nullopt;
      }

      std::wstring result(value, value_len > 0 ? value_len - 1 : 0);
      free(value);
      return result;
    }
  } // namespace

  std::string NowIsoUtcForLog()
  {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto now_t = system_clock::to_time_t(now);

    std::tm tm{};
    aw::util::UtcTime(now_t, &tm);

    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    char out[40];
    snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
    return out;
  }

  bool PrepareSelfcheckRunRoot(const std::string &selfcheck_name,
                               std::filesystem::path *base,
                               std::string *error)
  {
    if (!base)
    {
      if (error)
      {
        *error = "selfcheck base output is null";
      }
      return false;
    }

    const auto run_id =
        selfcheck_name + "_" + std::to_string(aw::runner::CurrentProcessIdPortable()) + "_" +
        std::to_string(aw::runner::NowUnixMs());
    *base = std::filesystem::temp_directory_path() / run_id;

    try
    {
      aw::util::EnsureDir(*base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    return true;
  }

  bool ConfigureRunnerCefSettings(CefSettings *settings,
                                  const std::filesystem::path &cache_dir,
                                  std::string *error)
  {
    if (!settings)
    {
      if (error)
      {
        *error = "cef settings is null";
      }
      return false;
    }

    settings->no_sandbox = 1;
    settings->windowless_rendering_enabled = 0;
    settings->command_line_args_disabled = 0;
    settings->multi_threaded_message_loop = 0;

    try
    {
      const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
      CefString(&settings->resources_dir_path) = exe_dir.wstring();
      const auto locales_dir = exe_dir / "locales";
      if (std::filesystem::exists(locales_dir))
      {
        CefString(&settings->locales_dir_path) = locales_dir.wstring();
      }
      aw::util::EnsureDir(cache_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    catch (...)
    {
      if (error)
      {
        *error = "failed to configure CEF settings";
      }
      return false;
    }

    CefString(&settings->cache_path) = cache_dir.wstring();
    return true;
  }

  ScopedEnvVar::ScopedEnvVar(std::wstring name, std::wstring value) : name_(std::move(name))
  {
    if (auto existing = ReadCrtEnvVar(name_); existing && !existing->empty())
    {
      had_old_ = true;
      old_value_ = std::move(*existing);
    }

    _wputenv_s(name_.c_str(), value.c_str());
    SetEnvironmentVariableW(name_.c_str(), value.c_str());
  }

  ScopedEnvVar::~ScopedEnvVar()
  {
    if (had_old_)
    {
      _wputenv_s(name_.c_str(), old_value_.c_str());
      SetEnvironmentVariableW(name_.c_str(), old_value_.c_str());
      return;
    }

    _wputenv_s(name_.c_str(), L"");
    SetEnvironmentVariableW(name_.c_str(), nullptr);
  }

  std::string PathToUtf8(const std::filesystem::path &path)
  {
    const auto u8 = path.u8string();
    std::string out;
    out.reserve(u8.size());
    for (char8_t c : u8)
    {
      out.push_back(static_cast<char>(c));
    }
    return out;
  }

  std::string PathToFileUrl(const std::filesystem::path &path)
  {
    std::string out = PathToUtf8(path);
    for (auto &c : out)
    {
      if (c == '\\')
      {
        c = '/';
      }
    }
    return std::string("file:///") + out;
  }

  bool ReadFileToString(const std::filesystem::path &path,
                        std::string *out,
                        std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "read buffer is null";
      }
      return false;
    }
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error)
      {
        *error = "failed to open: " + path.string();
      }
      return false;
    }
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    if (size < 0)
    {
      if (error)
      {
        *error = "failed to read: " + path.string();
      }
      return false;
    }
    const auto size_bytes = static_cast<std::streamsize>(size);
    out->assign(static_cast<size_t>(size), '\0');
    in.seekg(0, std::ios::beg);
    in.read(out->data(), size_bytes);
    if (!in)
    {
      if (error)
      {
        *error = "failed to read: " + path.string();
      }
      return false;
    }
    return true;
  }

  bool WriteFileToString(const std::filesystem::path &path,
                         const std::string &data,
                         std::string *error)
  {
    std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
      {
        *error = "failed to write: " + path.string();
      }
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out)
    {
      if (error)
      {
        *error = "failed to write: " + path.string();
      }
      return false;
    }
    return true;
  }

  bool CopyDirectoryRecursive(const std::filesystem::path &src,
                              const std::filesystem::path &dst,
                              std::string *error)
  {
    std::error_code ec;
    if (!std::filesystem::exists(src, ec))
    {
      return true;
    }
    if (!std::filesystem::is_directory(src, ec))
    {
      if (error)
      {
        *error = "source is not a directory: " + src.string();
      }
      return false;
    }
    std::filesystem::create_directories(dst, ec);
    if (ec)
    {
      if (error)
      {
        *error = "failed to create dir: " + dst.string();
      }
      return false;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(src, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
    {
      if (ec)
      {
        if (error)
        {
          *error = "failed to read dir: " + src.string();
        }
        return false;
      }
      const auto &entry = *it;
      const auto rel = entry.path().lexically_relative(src);
      const auto target = dst / rel;
      if (entry.is_directory(ec))
      {
        std::filesystem::create_directories(target, ec);
        if (ec)
        {
          if (error)
          {
            *error = "failed to create dir: " + target.string();
          }
          return false;
        }
        continue;
      }
      if (!entry.is_regular_file(ec))
      {
        continue;
      }
      std::filesystem::create_directories(target.parent_path(), ec);
      if (ec)
      {
        if (error)
        {
          *error = "failed to create dir: " + target.parent_path().string();
        }
        return false;
      }
      std::filesystem::copy_file(entry.path(), target,
                                 std::filesystem::copy_options::overwrite_existing, ec);
      if (ec)
      {
        if (error)
        {
          *error = "failed to copy file: " + entry.path().string();
        }
        return false;
      }
    }
    return true;
  }

  void RemoveIfExists(const std::filesystem::path &path)
  {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }

} // namespace aw::runner
