#include "runner-common/env_isolation_selfcheck.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "store/store_api.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "util/fs.h"

namespace aw::runner::shared
{
  namespace
  {
    struct ScopedEnvVar
    {
      ScopedEnvVar(const char *name, const std::string &value) : name_(name)
      {
#if defined(_WIN32)
        char *current = nullptr;
        size_t current_len = 0;
        if (_dupenv_s(&current, &current_len, name) == 0 && current)
        {
          had_old_ = true;
          old_value_ = current;
          free(current);
        }
        _putenv_s(name, value.c_str());
#else
        const char *current = std::getenv(name);
        if (current)
        {
          had_old_ = true;
          old_value_ = current;
        }
        setenv(name, value.c_str(), 1);
#endif
      }

      ~ScopedEnvVar()
      {
#if defined(_WIN32)
        _putenv_s(name_, had_old_ ? old_value_.c_str() : "");
#else
        if (had_old_)
        {
          setenv(name_, old_value_.c_str(), 1);
        }
        else
        {
          unsetenv(name_);
        }
#endif
      }

      const char *name_;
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

    bool ReadTextFile(const std::filesystem::path &path,
                      std::string *out,
                      std::string *error)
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

  bool RunEnvIsolationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error)
  {
    const auto base = std::filesystem::temp_directory_path() / "core_env_isolation_selfcheck";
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

    ScopedEnvVar scoped_appdata("APPDATA", base.string());
    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
      struct Output
      {
        bool ok = false;
        std::string report;
        std::string error;
      } out;

      std::vector<std::string> lines;
      auto fail = [&](const std::string &message)
      {
        throw std::runtime_error(message);
      };
      auto sanitize_env_id_for_path = [](const std::string &env_id)
      {
        std::string out;
        out.reserve(env_id.size());
        for (char ch : env_id)
        {
          const bool ok =
              (ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') ||
              ch == '-' || ch == '_';
          out.push_back(ok ? ch : '_');
        }
        return out.empty() ? std::string("env_default") : out;
      };

      try
      {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          fail(err.empty() ? "SeedWorkspace failed" : err);
        }

        std::vector<aw::store::EnvironmentRow> environments;
        if (!api.ListEnvironments(&environments, &err) || environments.empty())
        {
          fail(err.empty() ? "ListEnvironments failed" : err);
        }

        aw::store::EnvironmentRow env_a;
        if (!api.CreateEnvironment("Isolated A", false, &env_a, &err))
        {
          fail(err.empty() ? "CreateEnvironment A failed" : err);
        }
        aw::store::EnvironmentRow env_b;
        if (!api.CreateEnvironment("Isolated B", false, &env_b, &err))
        {
          fail(err.empty() ? "CreateEnvironment B failed" : err);
        }
        if (!api.SetDefaultEnvironment(env_a.env_id, &err))
        {
          fail(err.empty() ? "SetDefaultEnvironment failed" : err);
        }

        aw::store::WorkspaceRow ws;
        if (!api.CreateWorkspace("Env Isolation Selfcheck", std::nullopt, std::nullopt, false, &ws, &err))
        {
          fail(err.empty() ? "CreateWorkspace failed" : err);
        }

        aw::store::DesktopNodeRow pane_a;
        if (!api.CreateDesktopNode(ws.workspace_id,
                                   "pane",
                                   "open",
                                   std::optional<std::string>("Env A Pane"),
                                   std::optional<std::string>("https://example.com/a"),
                                   std::nullopt,
                                   std::optional<std::string>("#16a34a"),
                                   false,
                                   std::optional<std::string>("live_loading"),
                                   std::nullopt,
                                   std::nullopt,
                                   std::nullopt,
                                   20.0,
                                   20.0,
                                   420.0,
                                   280.0,
                                   std::nullopt,
                                   true,
                                   std::optional<std::string>("tab_env_a"),
                                   &pane_a,
                                   &err))
        {
          fail(err.empty() ? "CreateDesktopNode A failed" : err);
        }

        aw::store::DesktopNodeRow pane_b;
        if (!api.CreateDesktopNode(ws.workspace_id,
                                   "pane",
                                   "open",
                                   std::optional<std::string>("Env B Pane"),
                                   std::optional<std::string>("https://example.com/b"),
                                   std::nullopt,
                                   std::optional<std::string>("#2563eb"),
                                   false,
                                   std::optional<std::string>("live_loading"),
                                   std::nullopt,
                                   std::nullopt,
                                   std::nullopt,
                                   80.0,
                                   80.0,
                                   420.0,
                                   280.0,
                                   std::nullopt,
                                   false,
                                   std::optional<std::string>("tab_env_b"),
                                   &pane_b,
                                   &err))
        {
          fail(err.empty() ? "CreateDesktopNode B failed" : err);
        }

        aw::store::PaneEnvBindingRow binding_a;
        if (!api.BindPaneToEnvironment(pane_a.node_id, env_a.env_id, &binding_a, &err))
        {
          fail(err.empty() ? "BindPaneToEnvironment A failed" : err);
        }
        aw::store::PaneEnvBindingRow binding_b;
        if (!api.BindPaneToEnvironment(pane_b.node_id, env_b.env_id, &binding_b, &err))
        {
          fail(err.empty() ? "BindPaneToEnvironment B failed" : err);
        }

        auto check_a = api.GetPaneEnvironmentBinding(pane_a.node_id, &err);
        auto check_b = api.GetPaneEnvironmentBinding(pane_b.node_id, &err);
        if (!check_a || check_a->env_id != env_a.env_id || !check_b || check_b->env_id != env_b.env_id)
        {
          fail(err.empty() ? "pane environment binding not persisted" : err);
        }

        const auto appdata_dir = aw::util::GetAppDataDir();
        const auto cache_a = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_a.env_id);
        const auto cache_b = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_b.env_id);
        if (cache_a == cache_b)
        {
          fail("env cache path collision detected");
        }

        aw::util::EnsureDir(cache_a);
        aw::util::EnsureDir(cache_b);
        std::ofstream(cache_a / "probe.txt", std::ios::binary | std::ios::trunc) << "env=" << env_a.env_id;
        std::ofstream(cache_b / "probe.txt", std::ios::binary | std::ios::trunc) << "env=" << env_b.env_id;

        std::vector<aw::store::PaneEnvBindingRow> all_bindings;
        if (!api.ListPaneEnvironmentBindings(&all_bindings, &err))
        {
          fail(err.empty() ? "ListPaneEnvironmentBindings failed" : err);
        }

        out.ok = true;
        out.report = "env_isolation_selfcheck=PASS\n";
        out.report += "cache_a=" + cache_a.string() + "\n";
        out.report += "cache_b=" + cache_b.string() + "\n";
        out.report += "pane_env_bindings=" + std::to_string(all_bindings.size()) + "\n";
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error = e.what();
        out.report = "env_isolation_selfcheck=FAIL\nerror=" + out.error + "\n";
      }
      return out; });

    const auto result = future.get();
    worker.StopAndJoin();
    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error.empty() ? "env isolation selfcheck failed" : result.error;
    }
    if (out_dir)
    {
      std::string write_err;
      WriteTextFile(*out_dir / "env_isolation_selfcheck.txt", result.report, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }

    return result.ok;
  }

} // namespace aw::runner::shared
