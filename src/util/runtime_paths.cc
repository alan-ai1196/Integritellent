#include "util/runtime_paths.h"

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

#include <cstdlib>
#include <fstream>
#include <optional>
#include <stdexcept>

#include "spdlog/spdlog.h"

namespace aw::util
{
  namespace
  {

    struct AppDataState
    {
      std::filesystem::path base;
      AppDataMigrationResult migration;
      bool logged = false;
    };

    std::filesystem::path GetExePathPath()
    {
#if defined(_WIN32)
      wchar_t buffer[MAX_PATH] = {};
      const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
      if (len == 0 || len >= MAX_PATH)
      {
        throw std::runtime_error("GetModuleFileNameW failed");
      }
      return std::filesystem::path(buffer);
#elif defined(__APPLE__)
      uint32_t size = 0;
      _NSGetExecutablePath(nullptr, &size);
      std::string buffer(size + 1, '\0');
      if (_NSGetExecutablePath(buffer.data(), &size) != 0)
      {
        throw std::runtime_error("_NSGetExecutablePath failed");
      }
      return std::filesystem::weakly_canonical(std::filesystem::path(buffer.c_str()));
#else
      std::string buffer(4096, '\0');
      const auto len = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
      if (len <= 0)
      {
        throw std::runtime_error("readlink(/proc/self/exe) failed");
      }
      buffer[static_cast<size_t>(len)] = '\0';
      return std::filesystem::path(buffer.c_str());
#endif
    }

    const std::vector<std::wstring> &GetCommandLineArgs()
    {
      static std::vector<std::wstring> args = []()
      {
#if defined(_WIN32)
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::vector<std::wstring> out;
        if (argv && argc > 0)
        {
          out.reserve(static_cast<size_t>(argc));
          for (int i = 0; i < argc; i++)
          {
            out.emplace_back(argv[i] ? argv[i] : L"");
          }
        }
        if (argv)
        {
          LocalFree(argv);
        }
        return out;
#else
        return std::vector<std::wstring>{};
#endif
      }();
      return args;
    }

    std::optional<std::wstring> GetSwitchValue(std::wstring_view name)
    {
      const std::wstring prefix = std::wstring(name) + L"=";
      const auto &args = GetCommandLineArgs();
      for (size_t i = 1; i < args.size(); i++)
      {
        const auto &arg = args[i];
        if (arg == name)
        {
          if (i + 1 < args.size())
          {
            return args[i + 1];
          }
          return std::nullopt;
        }
        if (arg.rfind(prefix, 0) == 0)
        {
          return std::wstring(arg.substr(prefix.size()));
        }
      }
      return std::nullopt;
    }

    bool HasSwitch(std::wstring_view name)
    {
      const std::wstring prefix = std::wstring(name) + L"=";
      const auto &args = GetCommandLineArgs();
      for (size_t i = 1; i < args.size(); i++)
      {
        const auto &arg = args[i];
        if (arg == name)
        {
          return true;
        }
        if (arg.rfind(prefix, 0) == 0)
        {
          return true;
        }
      }
      return false;
    }

    bool PathHasIndex(const std::filesystem::path &dir)
    {
      std::error_code ec;
      const auto index = dir / "index.html";
      return std::filesystem::exists(index, ec) && !ec;
    }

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
        ec.clear();
      }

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

    std::filesystem::path ResolveRepoRootFromArgs()
    {
      if (auto root = GetSwitchValue(L"--root"))
      {
        return std::filesystem::path(*root);
      }

      const auto cwd = std::filesystem::current_path();
      if (auto found = TryFindRepoRootUpwards(cwd))
      {
        return *found;
      }

      try
      {
        const auto exe_dir = GetExePathPath().parent_path();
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

    std::string JoinLabels(const std::vector<std::string> &items)
    {
      if (items.empty())
      {
        return "-";
      }
      std::string out;
      for (size_t i = 0; i < items.size(); i++)
      {
        if (i > 0)
          out.append(", ");
        out.append(items[i]);
      }
      return out;
    }

    bool EnsureDir(const std::filesystem::path &dir, std::string *error)
    {
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      if (ec)
      {
        if (error)
        {
          *error = "failed to create dir: " + dir.string();
        }
        return false;
      }
      return true;
    }

    bool CopyFileIfExists(const std::filesystem::path &src,
                          const std::filesystem::path &dst,
                          const std::string &label,
                          AppDataMigrationResult *result)
    {
      std::error_code ec;
      if (!std::filesystem::exists(src, ec) || ec)
      {
        return true;
      }
      if (!EnsureDir(dst.parent_path(), nullptr))
      {
        if (result)
        {
          result->errors.push_back("mkdir:" + dst.parent_path().string());
        }
        return false;
      }
      std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
      if (ec)
      {
        if (result)
        {
          result->errors.push_back("copy:" + src.string());
        }
        return false;
      }
      if (result)
      {
        result->copied.push_back(label);
      }
      return true;
    }

    bool CopyDirectoryRecursive(const std::filesystem::path &src,
                                const std::filesystem::path &dst,
                                const std::string &label,
                                AppDataMigrationResult *result)
    {
      std::error_code ec;
      if (!std::filesystem::exists(src, ec))
      {
        return true;
      }
      if (!std::filesystem::is_directory(src, ec))
      {
        if (result)
        {
          result->errors.push_back("not_dir:" + src.string());
        }
        return false;
      }
      if (!EnsureDir(dst, nullptr))
      {
        if (result)
        {
          result->errors.push_back("mkdir:" + dst.string());
        }
        return false;
      }
      for (auto it = std::filesystem::recursive_directory_iterator(src, ec);
           it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
      {
        if (ec)
        {
          if (result)
          {
            result->errors.push_back("iter:" + src.string());
          }
          return false;
        }
        const auto &entry = *it;
        if (entry.is_directory(ec))
        {
          const auto target = dst / entry.path().lexically_relative(src);
          EnsureDir(target, nullptr);
          continue;
        }
        if (!entry.is_regular_file(ec))
        {
          continue;
        }
        const auto target = dst / entry.path().lexically_relative(src);
        if (!EnsureDir(target.parent_path(), nullptr))
        {
          if (result)
          {
            result->errors.push_back("mkdir:" + target.parent_path().string());
          }
          return false;
        }
        std::filesystem::copy_file(entry.path(), target,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec)
        {
          if (result)
          {
            result->errors.push_back("copy:" + entry.path().string());
          }
          return false;
        }
      }
      if (result)
      {
        result->copied.push_back(label);
      }
      return true;
    }

    std::optional<std::filesystem::path> FindLatestFile(const std::filesystem::path &root)
    {
      std::error_code ec;
      if (!std::filesystem::exists(root, ec))
      {
        return std::nullopt;
      }
      std::optional<std::filesystem::path> best;
      std::filesystem::file_time_type best_time;
      for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
           it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
      {
        if (ec)
        {
          break;
        }
        const auto &entry = *it;
        if (!entry.is_regular_file(ec))
        {
          continue;
        }
        const auto ts = entry.last_write_time(ec);
        if (ec)
        {
          continue;
        }
        if (!best || ts > best_time)
        {
          best = entry.path();
          best_time = ts;
        }
      }
      return best;
    }

    bool WriteMarkerFile(const std::filesystem::path &path,
                         const AppDataMigrationResult &result)
    {
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        return false;
      }
      out << "migration_from=" << result.legacy_root.string() << "\n";
      out << "migration_to=" << result.canonical_root.string() << "\n";
      out << "copied=" << JoinLabels(result.copied) << "\n";
      return static_cast<bool>(out);
    }

    std::filesystem::path ResolveAppDataBase()
    {
#if defined(_WIN32)
      const DWORD required = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
      if (required == 0)
      {
        return GetExePathPath().parent_path() / "appdata";
      }
      std::wstring buffer;
      buffer.resize(required);
      const DWORD written = GetEnvironmentVariableW(L"APPDATA", buffer.data(), required);
      if (written == 0)
      {
        return GetExePathPath().parent_path() / "appdata";
      }
      if (!buffer.empty() && buffer.back() == L'\0')
      {
        buffer.pop_back();
      }
      return std::filesystem::path(buffer);
#else
      if (const char *appdata = std::getenv("APPDATA"))
      {
        return std::filesystem::path(appdata);
      }
      if (const char *xdg = std::getenv("XDG_DATA_HOME"))
      {
        return std::filesystem::path(xdg);
      }
      if (const char *home = std::getenv("HOME"))
      {
        return std::filesystem::path(home) / ".local" / "share";
      }
      return GetExePathPath().parent_path() / "appdata";
#endif
    }

    AppDataState ComputeAppDataState(const std::filesystem::path &base)
    {
      AppDataState state;
      state.base = base;
      state.migration.canonical_root = base / "Integritellent";
      state.migration.legacy_root = base / "AgenticWorkspace";

      std::error_code ec;
      const bool canonical_exists =
          std::filesystem::exists(state.migration.canonical_root, ec) && !ec;
      ec.clear();
      const bool legacy_exists =
          std::filesystem::exists(state.migration.legacy_root, ec) && !ec;

      if (canonical_exists && legacy_exists)
      {
        state.migration.skipped_both_present = true;
        return state;
      }

      if (legacy_exists && !canonical_exists)
      {
        state.migration.performed = true;
        EnsureDir(state.migration.canonical_root, nullptr);
        CopyFileIfExists(state.migration.legacy_root / "workspace" / "integritellent.db",
                         state.migration.canonical_root / "workspace" / "integritellent.db",
                         "workspace/integritellent.db", &state.migration);
        CopyDirectoryRecursive(state.migration.legacy_root / "workspace" / "snapshots",
                               state.migration.canonical_root / "workspace" / "snapshots",
                               "workspace/snapshots", &state.migration);
        CopyDirectoryRecursive(state.migration.legacy_root / "workspace" / "payloads",
                               state.migration.canonical_root / "workspace" / "payloads",
                               "workspace/payloads", &state.migration);
        CopyDirectoryRecursive(state.migration.legacy_root / "templates",
                               state.migration.canonical_root / "templates",
                               "templates", &state.migration);
        const auto latest_log = FindLatestFile(state.migration.legacy_root / "logs");
        if (latest_log)
        {
          const auto dst =
              state.migration.canonical_root / "logs" / latest_log->filename();
          CopyFileIfExists(*latest_log, dst,
                           std::string("logs/") + latest_log->filename().string(),
                           &state.migration);
        }
        const auto marker =
            state.migration.canonical_root / "migration_from_agenticworkspace.txt";
        if (!WriteMarkerFile(marker, state.migration))
        {
          state.migration.errors.push_back("marker:" + marker.string());
        }
      }

      return state;
    }

    AppDataState &GetAppDataState()
    {
      static AppDataState state = ComputeAppDataState(ResolveAppDataBase());
      const auto current_base = ResolveAppDataBase();
      if (state.base != current_base)
      {
        state = ComputeAppDataState(current_base);
      }
      return state;
    }

  } // namespace

  std::wstring GetExePath()
  {
    return GetExePathPath().wstring();
  }

  std::wstring GetExeDir()
  {
    return GetExePathPath().parent_path().wstring();
  }

  std::wstring GetAppDataRoot()
  {
    return GetAppDataState().migration.canonical_root.wstring();
  }

  UiRootResolution GetUiRootResolution()
  {
    static UiRootResolution resolution = []()
    {
      UiRootResolution out;

      if (auto ui_override = GetSwitchValue(L"--ui-dist"))
      {
        const auto override_path = std::filesystem::path(*ui_override);
        if (PathHasIndex(override_path))
        {
          out.path = override_path;
          out.priority = UiRootPriority::kP1;
          out.portable_ui = false;
          return out;
        }
      }

      const auto exe_dir = GetExePathPath().parent_path();
      const auto exe_ui = exe_dir / "ui";
      if (PathHasIndex(exe_ui))
      {
        out.path = exe_ui;
        out.priority = UiRootPriority::kP2;
        out.portable_ui = true;
        return out;
      }

      const auto exe_apps_ui = exe_dir / "apps" / "ui" / "dist";
      if (PathHasIndex(exe_apps_ui))
      {
        out.path = exe_apps_ui;
        out.priority = UiRootPriority::kP3;
        out.portable_ui = false;
        return out;
      }

      const auto repo_root = ResolveRepoRootFromArgs();
      const auto repo_ui = repo_root / "apps" / "ui" / "dist";
      if (PathHasIndex(repo_ui))
      {
        out.path = repo_ui;
      }
      else
      {
        const auto repo_packaged_ui = repo_root / "ui";
        if (PathHasIndex(repo_packaged_ui))
        {
          out.path = repo_packaged_ui;
        }
        else
        {
          out.path = repo_ui;
        }
      }
      out.priority = UiRootPriority::kP4;
      out.portable_ui = false;
      return out;
    }();

    return resolution;
  }

  std::wstring GetUiRootDir()
  {
    return GetUiRootResolution().path.wstring();
  }

  std::string UiRootPriorityLabel(UiRootPriority priority)
  {
    switch (priority)
    {
    case UiRootPriority::kP1:
      return "P1";
    case UiRootPriority::kP2:
      return "P2";
    case UiRootPriority::kP3:
      return "P3";
    case UiRootPriority::kP4:
      return "P4";
    }
    return "P4";
  }

  TemplatesDirResolution GetTemplatesDirResolution()
  {
    TemplatesDirResolution out;

    if (auto override_dir = GetSwitchValue(L"--templates-dir"))
    {
      const auto override_path = std::filesystem::path(*override_dir);
      std::error_code ec;
      if (std::filesystem::exists(override_path, ec) && !ec)
      {
        out.path = override_path;
        out.priority = UiRootPriority::kP1;
        return out;
      }
    }

    const auto exe_dir = GetExePathPath().parent_path();
    const auto exe_templates = exe_dir / "templates";
    std::error_code ec;
    if (std::filesystem::exists(exe_templates, ec) && !ec)
    {
      out.path = exe_templates;
      out.priority = UiRootPriority::kP2;
      return out;
    }

    const auto appdata_templates = std::filesystem::path(GetAppDataRoot()) / "templates";
    if (std::filesystem::exists(appdata_templates, ec) && !ec)
    {
      out.path = appdata_templates;
      out.priority = UiRootPriority::kP3;
      return out;
    }

    const auto legacy_templates =
        std::filesystem::path(GetAppDataState().migration.legacy_root) / "templates";
    if (std::filesystem::exists(legacy_templates, ec) && !ec)
    {
      out.path = legacy_templates;
      out.priority = UiRootPriority::kP4;
      return out;
    }

    out.path = appdata_templates;
    out.priority = UiRootPriority::kP3;
    return out;
  }

  std::wstring GetTemplatesDir()
  {
    return GetTemplatesDirResolution().path.wstring();
  }

  std::filesystem::path GetRepoRootDir()
  {
    static std::filesystem::path repo_root = ResolveRepoRootFromArgs();
    return repo_root;
  }

  bool IsDevUiForced()
  {
    return HasSwitch(L"--dev-ui");
  }

  const AppDataMigrationResult &GetAppDataMigrationResult()
  {
    return GetAppDataState().migration;
  }

  void LogAppDataMigrationStatus()
  {
    auto &state = GetAppDataState();
    if (state.logged)
    {
      return;
    }
    state.logged = true;

    const auto &migration = state.migration;
    if (migration.performed)
    {
      spdlog::info("MIGRATION_PERFORMED from={} to={} copied={}",
                   migration.legacy_root.string(), migration.canonical_root.string(),
                   JoinLabels(migration.copied));
      if (!migration.errors.empty())
      {
        spdlog::warn("MIGRATION_ERRORS {}", JoinLabels(migration.errors));
      }
    }
    else if (migration.skipped_both_present)
    {
      spdlog::info("MIGRATION_SKIPPED_BOTH_PRESENT legacy={} canonical={}",
                   migration.legacy_root.string(), migration.canonical_root.string());
    }
  }

} // namespace aw::util
