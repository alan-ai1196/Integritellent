#include "cef-shell/ipc_infrastructure_handler.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/ipc_infrastructure_envelope.h"
#include "cef-shell/win/main_window.h"
#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "integrations/support_bundle.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/runtime_paths.h"
#include "util/time_utils.h"

namespace aw
{
  namespace
  {

    std::string NowIsoUtc()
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

    std::string TrimWhitespace(std::string value)
    {
      auto is_space = [](unsigned char c)
      { return std::isspace(c) != 0; };
      size_t start = 0;
      while (start < value.size() && is_space(static_cast<unsigned char>(value[start])))
      {
        start++;
      }
      size_t end = value.size();
      while (end > start && is_space(static_cast<unsigned char>(value[end - 1])))
      {
        end--;
      }
      return value.substr(start, end - start);
    }

    std::optional<std::string> ReadTextFile(const std::filesystem::path &path)
    {
      const auto bytes = util::ReadFileBytes(path);
      if (!bytes)
      {
        return std::nullopt;
      }
      return std::string(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    }

    std::string ReadVersionString(const std::filesystem::path &exe_dir)
    {
      const auto version_path = exe_dir / "VERSION";
      auto text = ReadTextFile(version_path);
      if (!text)
      {
        return "";
      }
      return TrimWhitespace(*text);
    }

    // diagnostics.tailLogs responses embed the action log itself, so unlike
    // the other infrastructure queries they must not be audited back into
    // actions.jsonl: the UI polls this method every 800 ms while the Settings
    // Developer panel is open, and each audited response would re-enter the next
    // tail, compounding the log without bound.
    IpcResponse BuildTailLogsQueryEnvelopeResponse(nlohmann::json payload,
                                                   nlohmann::json context,
                                                   nlohmann::json target,
                                                   std::optional<std::string> correlation_id,
                                                   std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", "diagnostics.tailLogs"},
          {"query_plane", "infrastructure"},
          {"infra_scope", "diagnostics"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "query",
          "diagnostics.tailLogs",
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "qry");
      return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
    }

  } // namespace

  bool HandleInfrastructureQuery(const std::string &method,
                                 const nlohmann::json &params,
                                 CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                 IpcAsyncDeps async_deps,
                                 const InfrastructureHandlerDeps &deps)
  {
    auto *main_window = deps.main_window;
    const auto correlation_id = OptionalStringParam(params, "correlation_id");
    const auto trace_id = OptionalStringParam(params, "trace_id");

    if (method == "system.ping")
    {
      const auto response = BuildInfrastructureQueryEnvelopeResponse(
          "system.ping",
          "system",
          nlohmann::json{{"ok", true},
                         {"version", util::GetAppVersion()},
                         {"method", "system.ping"}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "system"}, {"entity_id", "runtime"}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "system.getBuildInfo")
    {
      auto worker = main_window ? main_window->store_worker() : std::shared_ptr<store::StoreWorker>();
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto exe_dir = std::filesystem::path(util::GetExeDir());
      const auto version_value = ReadVersionString(exe_dir);
      std::error_code version_ec;
      const bool portable_marker =
          std::filesystem::exists(exe_dir / "VERSION", version_ec) && !version_ec;
      const auto ui_resolution = util::GetUiRootResolution();
      const auto templates_resolution = util::GetTemplatesDirResolution();
      const bool portable_leakage =
          portable_marker && ui_resolution.priority == util::UiRootPriority::kP4;
      const std::string appdata_root = PathToUtf8(std::filesystem::path(util::GetAppDataRoot()));
      const std::string ui_root = PathToUtf8(ui_resolution.path);
      const std::string templates_dir = PathToUtf8(templates_resolution.path);
      const std::string version_label =
          version_value.empty() ? util::GetAppVersion() : version_value;

      auto future = worker->Post([appdata_root, ui_root, templates_dir, portable_leakage,
                                  version_label, correlation_id, trace_id](store::StoreApi &api)
                                 {
        int schema_version = 0;
        std::string err;
        if (!api.GetSchemaVersion(&schema_version, &err)) {
          return ErrorResponse(500, err.empty() ? "GetSchemaVersion failed" : err);
        }

        std::vector<store::SchemaVersionRow> migrations;
        if (!api.ListSchemaVersions(&migrations, &err)) {
          return ErrorResponse(500, err.empty() ? "ListSchemaVersions failed" : err);
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["version"] = version_label;
        resp["app_version"] = util::GetAppVersion();
        resp["commit"] = util::GetGitCommitShort();
        resp["build_timestamp_utc"] = util::GetBuildTimestampUtc();
        resp["build_config"] = util::GetBuildConfig();
        resp["cef_version"] = util::GetCefVersion();
        resp["db_schema_version"] = schema_version;
        resp["appdata_root"] = appdata_root;
        resp["ui_root"] = ui_root;
        resp["templates_dir"] = templates_dir;
        resp["portable_ui_leakage"] = portable_leakage;
        resp["migrations_applied"] = nlohmann::json::array();
        for (const auto& row : migrations) {
          resp["migrations_applied"].push_back(
              nlohmann::json{{"version", row.version}, {"applied_at_ms", row.applied_at_ms}});
        }
        resp["paths"] = nlohmann::json{
            {"workspace_root", util::GetWorkspaceRootPath().string()},
            {"workspace_db", util::GetWorkspaceDbPath().string()},
            {"logs_dir", util::GetLogsDirPath().string()},
        };
        return BuildInfrastructureQueryEnvelopeResponse(
            "system.getBuildInfo",
            "system",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "build_info"}, {"entity_id", "runtime"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "system.requestExit")
    {
      if (main_window)
      {
        main_window->RequestClose();
      }
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "system.requestExit",
          "system",
          nlohmann::json{{"ok", true}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "system"}, {"entity_id", "runtime"}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "diagnostics.collectBundle")
    {
      integrations::SupportBundleParams opts;
      const auto out_dir = params.value("out_dir", "");
      if (!out_dir.empty())
      {
        opts.out_dir = util::Utf8ToPath(out_dir);
      }
      opts.include_db = params.value("include_db", false);
      opts.include_actions_tail = params.value("include_actions_tail", true);
      opts.include_full_actions = params.value("include_full_actions", false);
      opts.include_snapshots = params.value("include_snapshots", false);
      opts.redact_urls = params.value("redact_urls", true);
      opts.actions_tail_lines = params.value("actions_tail_lines", 2000);
      if (opts.actions_tail_lines <= 0)
      {
        opts.actions_tail_lines = 2000;
      }

      auto future = std::async(std::launch::async, [opts, correlation_id, trace_id]()
                               {
        auto result = integrations::ExportSupportBundle(opts);
        if (!result.ok) {
          return BuildInfrastructureCommandEnvelopeResponse(
              "diagnostics.collectBundle",
              "diagnostics",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", result.error.empty() ? "export failed" : result.error},
              },
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "support_bundle"}, {"entity_id", "runtime"}},
              correlation_id,
              trace_id);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["path"] = result.bundle_path.string();
        resp["dir"] = result.bundle_dir.string();
        return BuildInfrastructureCommandEnvelopeResponse(
            "diagnostics.collectBundle",
            "diagnostics",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "support_bundle"}, {"entity_id", "runtime"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.pickDirectory")
    {
      const auto title = params.value("title", "Select Folder");
      std::wstring title_w = util::Utf8ToPath(title).wstring();
      BROWSEINFOW bi{};
      bi.hwndOwner = main_window ? main_window->hwnd() : nullptr;
      bi.lpszTitle = title_w.c_str();
      bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
      PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
      if (!pidl)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.pickDirectory",
            "shell",
            nlohmann::json{{"ok", true}, {"canceled", true}},
            nlohmann::json{{"title", title}},
            nlohmann::json{{"entity_type", "directory_picker"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      wchar_t path_buf[MAX_PATH] = {};
      if (!SHGetPathFromIDListW(pidl, path_buf))
      {
        CoTaskMemFree(pidl);
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.pickDirectory",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", "shell.pickDirectory failed"}},
            nlohmann::json{{"title", title}},
            nlohmann::json{{"entity_type", "directory_picker"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      CoTaskMemFree(pidl);
      const std::filesystem::path out_path(path_buf);
      const auto out_path_utf8 = PathToUtf8(out_path);
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "shell.pickDirectory",
          "shell",
          nlohmann::json{{"ok", true}, {"path", out_path_utf8}},
          nlohmann::json{{"title", title}},
          nlohmann::json{{"entity_type", "directory"}, {"entity_id", out_path_utf8}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "shell.pickFile")
    {
      const auto title = params.value("title", "Select File");
      const auto filter_name = params.value("filter_name", "");
      const auto filter_pattern = params.value("filter_pattern", "");
      const std::wstring title_w = util::Utf8ToPath(title).wstring();
      std::wstring filter;
      if (!filter_name.empty() && !filter_pattern.empty())
      {
        const auto name_w = util::Utf8ToPath(filter_name).wstring();
        const auto pattern_w = util::Utf8ToPath(filter_pattern).wstring();
        filter.append(name_w);
        filter.push_back(L'\0');
        filter.append(pattern_w);
        filter.push_back(L'\0');
      }
      filter.append(L"All Files");
      filter.push_back(L'\0');
      filter.append(L"*.*");
      filter.push_back(L'\0');

      wchar_t path_buf[MAX_PATH] = {};
      OPENFILENAMEW ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = main_window ? main_window->hwnd() : nullptr;
      ofn.lpstrFile = path_buf;
      ofn.nMaxFile = MAX_PATH;
      ofn.lpstrTitle = title_w.c_str();
      ofn.lpstrFilter = filter.c_str();
      ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                  OFN_NOCHANGEDIR;

      if (!GetOpenFileNameW(&ofn))
      {
        const DWORD err = CommDlgExtendedError();
        if (err == 0)
        {
          const auto response = BuildInfrastructureCommandEnvelopeResponse(
              "shell.pickFile",
              "shell",
              nlohmann::json{{"ok", true}, {"canceled", true}},
              nlohmann::json{{"title", title}},
              nlohmann::json{{"entity_type", "file_picker"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
          callback->Success(response.payload.c_str());
          return true;
        }
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.pickFile",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", "shell.pickFile failed"}},
            nlohmann::json{{"title", title}},
            nlohmann::json{{"entity_type", "file_picker"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const std::filesystem::path out_path(path_buf);
      const auto out_path_utf8 = PathToUtf8(out_path);
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "shell.pickFile",
          "shell",
          nlohmann::json{{"ok", true}, {"path", out_path_utf8}},
          nlohmann::json{{"title", title}},
          nlohmann::json{{"entity_type", "file"}, {"entity_id", out_path_utf8}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "shell.openPath")
    {
      const auto path = params.value("path", "");
      if (path.empty())
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.openPath",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "shell.openPath: missing path"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "filesystem_path"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      // Contain the target to the roots the shell legitimately surfaces to
      // the UI (app data and templates); the renderer must not be able to
      // launch arbitrary filesystem paths through ShellExecuteW.
      const auto canonical = util::TryCanonicalize(util::Utf8ToPath(path));
      const auto appdata_root =
          util::TryCanonicalize(std::filesystem::path(util::GetAppDataRoot()));
      const auto templates_root =
          util::TryCanonicalize(util::GetTemplatesDirResolution().path);
      const bool contained =
          canonical &&
          ((appdata_root && util::IsPathWithinRoot(*canonical, *appdata_root)) ||
           (templates_root && util::IsPathWithinRoot(*canonical, *templates_root)));
      if (!canonical)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.openPath",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "shell.openPath: path does not resolve"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "filesystem_path"}, {"entity_id", path}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      if (!contained)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.openPath",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 403}, {"error", "shell.openPath: path outside app data and templates roots"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "filesystem_path"}, {"entity_id", path}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const auto result = ShellExecuteW(nullptr, L"open", canonical->c_str(), nullptr, nullptr,
                                        SW_SHOWNORMAL);
      if (reinterpret_cast<intptr_t>(result) <= 32)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.openPath",
            "shell",
            nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", "shell.openPath failed"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "filesystem_path"}, {"entity_id", path}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "shell.openPath",
          "shell",
          nlohmann::json{{"ok", true}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "filesystem_path"}, {"entity_id", path}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "diagnostics.setSafeModeOverride")
    {
      if (!main_window)
      {
        callback->Failure(409, "main window unavailable");
        return true;
      }
      const bool enabled = params.value("enabled", false);
      main_window->risk_policy().safe_mode_override = enabled;
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", NowIsoUtc()},
          {"level", "audit"},
          {"kind", "safe_mode_override"},
          {"run_id", "ui"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", {{"enabled", enabled}}}});
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "diagnostics.setSafeModeOverride",
          "diagnostics",
          nlohmann::json{{"ok", true}, {"enabled", enabled}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "risk_policy"}, {"entity_id", "safe_mode_override"}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "diagnostics.tailLogs")
    {
      const int max_lines = std::clamp(params.value("max_lines", 200), 1, 2000);
      const auto filter = params.value("filter", "");
      const auto log_path = util::GetActionsLogPath();

      auto future = std::async(
          std::launch::async,
          [max_lines, filter, log_path, correlation_id, trace_id]()
          {
            std::ifstream in(log_path, std::ios::in | std::ios::binary);
            std::deque<std::string> lines;
            if (in.is_open())
            {
              std::string line;
              while (std::getline(in, line))
              {
                if (!filter.empty() && line.find(filter) == std::string::npos)
                {
                  continue;
                }
                lines.push_back(std::move(line));
                if (static_cast<int>(lines.size()) > max_lines)
                {
                  lines.pop_front();
                }
              }
            }
            nlohmann::json items = nlohmann::json::array();
            for (const auto &entry : lines)
            {
              try
              {
                items.push_back(util::ParseJsonOrThrow(entry));
              }
              catch (...)
              {
              }
            }
            return BuildTailLogsQueryEnvelopeResponse(
                nlohmann::json{{"ok", true}, {"items", std::move(items)}},
                nlohmann::json{{"max_lines", max_lines},
                               {"filter", filter.empty() ? nlohmann::json(nullptr) : nlohmann::json(filter)}},
                nlohmann::json{{"entity_type", "action_log"}, {"entity_id", "global"}},
                correlation_id,
                trace_id);
          });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
