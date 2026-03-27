#include "app/cef/ipc_router.h"
#include "app/cef/ipc_desktop_graph_handler.h"
#include "app/cef/ipc_env_handler.h"
#include "app/cef/ipc_infrastructure_envelope.h"
#include "app/cef/ipc_live_browser_handler.h"
#include "app/cef/ipc_share_template_handler.h"
#include "app/cef/ipc_snapshot_handler.h"
#include "app/cef/ipc_workspace_handler.h"
#include "app/cef/ipc_capability_handler.h"
#include "app/cef/ipc_handler_support.h"
#include "app/cef/ipc_settings_plugin_storage_handler.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <shellapi.h>
#include <string>
#include <thread>
#include <utility>
#include <unordered_map>
#include <vector>

#include <commdlg.h>
#include <shlobj.h>

#include "app/win/main_window.h"
#include "app/workspace_layout.h"
#include "audit/action_log.h"
#include "bridge/devtools_client.h"
#include "bridge/snapshot.h"
#include "contracts/envelope.h"
#include "include/cef_task.h"
#include "include/cef_command_line.h"
#include "integrations/log_indexer.h"
#include "integrations/log_indexer_service.h"
#include "integrations/agent_runtime.h"
#include "integrations/collab_runtime.h"
#include "integrations/plugin_runtime.h"
#include "integrations/ui_settings_schema.h"
#include "integrations/snapshot_payload.h"
#include "integrations/storage_governance.h"
#include "integrations/support_bundle.h"
#include "integrations/template_share.h"
#include "integrations/workspace_snapshot.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/build_info.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"
#include <atomic>
#include <unordered_set>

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
      gmtime_s(&tm, &now_t);

      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
    }

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

    void PostToUi(std::function<void()> fn)
    {
      CefPostTask(TID_UI, new LambdaTask(std::move(fn)));
    }

    void PostDelayedToUi(int delay_ms, std::function<void()> fn)
    {
      CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
    }

    std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params);
    CefRefPtr<CefBrowser> GetLiveBrowser(MainWindow *main_window, const std::string &pane_id);
    CefRefPtr<bridge::DevToolsClient> GetLiveDevTools(MainWindow *main_window,
                                                      const std::string &pane_id);
    IpcResponse BuildWorldStateResponse(aw::store::StoreApi &api,
                                        const std::string &requested_workspace_id);
    IpcResponse ApplyWorldAction(aw::store::StoreApi &api, const nlohmann::json &action);
    void AppendWorldAudit(const std::string &kind,
                          const std::string &run_id,
                          const nlohmann::json &payload);
    void AppendAgentAudit(const nlohmann::json &settings,
                          const std::string &kind,
                          const nlohmann::json &payload);
    nlohmann::json WorkspaceRowToJson(const aw::store::WorkspaceRow &row);
    nlohmann::json BlockWithPropertiesToJson(const aw::store::BlockWithProperties &row);
    nlohmann::json LogEventRowToJson(const aw::store::LogEventIndexRow &row);
    nlohmann::json RunSummaryToJson(const aw::store::BlockWithProperties &row);
    nlohmann::json SchemaRowToJson(const aw::store::SchemaRow &row);
    nlohmann::json ViewRowToJson(const aw::store::ViewRow &row);
    std::optional<aw::store::QueryCursor> ParseRunCursor(const nlohmann::json &cursor,
                                                         std::string *error);
    nlohmann::json RunCursorToJson(const aw::store::QueryCursor &cursor);
    std::optional<aw::store::QueryCursor> ParseViewCursor(const nlohmann::json &cursor,
                                                          std::string *error);
    nlohmann::json ViewCursorToJson(const aw::store::QueryCursor &cursor);
    std::optional<aw::store::LogEventQueryCursor> ParseEventCursor(
        const nlohmann::json &cursor,
        std::string *error);
    nlohmann::json EventCursorToJson(const aw::store::LogEventQueryCursor &cursor);
    bool ParsePropertyMap(const nlohmann::json &input, aw::store::PropertyMap *out,
                          std::string *error);
    nlohmann::json EnvironmentRowToJson(const aw::store::EnvironmentRow &row);
    nlohmann::json PaneEnvBindingRowToJson(const aw::store::PaneEnvBindingRow &row);

    bool IsHttpUrl(const std::string &url)
    {
      std::string lower = url;
      for (auto &c : lower)
      {
        if (c >= 'A' && c <= 'Z')
        {
          c = static_cast<char>(c - 'A' + 'a');
        }
      }
      return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
    }

    std::string ExtractOriginFromUrl(const std::string &url)
    {
      const auto scheme_pos = url.find("://");
      if (scheme_pos == std::string::npos)
      {
        return "";
      }
      const auto rest = url.substr(scheme_pos + 3);
      const auto slash_pos = rest.find('/');
      const auto hostport = (slash_pos == std::string::npos) ? rest : rest.substr(0, slash_pos);
      return url.substr(0, scheme_pos + 3) + hostport;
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

    struct SnapshotCaptureContext;
    struct FreezeNowContext;
    struct SnapshotLoadResult;
    struct SnapshotRestoreContext;
    std::optional<std::string> ReadPropText(const store::PropertyMap &props,
                                            const std::string &key);
    SnapshotLoadResult LoadSnapshotPayload(store::StoreApi &api,
                                           const std::string &snapshot_id);
    nlohmann::json ParseJsonOrNull(const std::optional<std::string> &value);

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

    std::filesystem::path GetUiSettingsPath()
    {
      return util::GetAppDataDir() / "ui_settings.json";
    }

    nlohmann::json LoadUiSettings(bool *normalized_changed = nullptr)
    {
      bool changed = false;
      nlohmann::json out = nlohmann::json::object();
      auto text = ReadTextFile(GetUiSettingsPath());
      if (!text)
      {
        integrations::NormalizeUiSettings(&out, &changed, nullptr);
        if (normalized_changed)
        {
          *normalized_changed = changed;
        }
        return out;
      }
      try
      {
        out = util::ParseJsonStrict(*text);
      }
      catch (...)
      {
        out = nlohmann::json::object();
      }
      integrations::NormalizeUiSettings(&out, &changed, nullptr);
      if (normalized_changed)
      {
        *normalized_changed = changed;
      }
      return out;
    }

    bool WriteUiSettings(const nlohmann::json &settings, std::string *error)
    {
      const auto path = GetUiSettingsPath();
      util::EnsureDir(path.parent_path());
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
        {
          *error = "failed to open ui_settings.json";
        }
        return false;
      }
      out << util::DumpCanonical(settings);
      return static_cast<bool>(out);
    }

    nlohmann::json BuildStorageGovernanceJson(const nlohmann::json &settings)
    {
      const auto parsed = integrations::ParseStorageQuotaConfig(settings);
      return integrations::SerializeStorageQuotaConfig(parsed);
    }

    bool IsStorageDegradedMode(const nlohmann::json &settings)
    {
      return integrations::ShouldBlockNewPersistentAssets(
          integrations::ParseStorageQuotaConfig(settings));
    }

    nlohmann::json BuildStorageUsageJson(const std::filesystem::path &appdata_dir)
    {
      const auto usage = integrations::ComputeStorageUsage(appdata_dir);
      nlohmann::json out = nlohmann::json::object();
      out["total_bytes"] = static_cast<int64_t>(usage.total_bytes);
      out["categories"] = nlohmann::json::object();
      for (const auto &category : integrations::StorageCategories())
      {
        const auto it = usage.by_category_bytes.find(category);
        const uint64_t bytes = it == usage.by_category_bytes.end() ? 0 : it->second;
        out["categories"][category] = static_cast<int64_t>(bytes);
      }
      return out;
    }

    nlohmann::json EnsurePluginSettingsValues(nlohmann::json *settings,
                                              const integrations::PluginManifest &manifest,
                                              bool *changed)
    {
      if (!settings || !settings->is_object())
      {
        return integrations::BuildPluginDefaultSettings(manifest);
      }
      auto &root = *settings;
      if (!root.contains("plugin_settings") || !root.at("plugin_settings").is_object())
      {
        root["plugin_settings"] = nlohmann::json::object();
        if (changed)
        {
          *changed = true;
        }
      }
      auto &plugins = root["plugin_settings"];
      if (!plugins.contains(manifest.plugin_id) || !plugins.at(manifest.plugin_id).is_object())
      {
        plugins[manifest.plugin_id] = nlohmann::json::object();
        if (changed)
        {
          *changed = true;
        }
      }
      auto &entry = plugins[manifest.plugin_id];
      nlohmann::json current_values = nlohmann::json::object();
      if (entry.contains("values") && entry.at("values").is_object())
      {
        current_values = entry.at("values");
      }
      const auto normalized =
          integrations::NormalizePluginSettings(manifest, current_values);
      const int schema_version =
          std::max(1, entry.value("schema_version", manifest.settings.schema_version));
      if (schema_version != manifest.settings.schema_version ||
          current_values != normalized ||
          !entry.contains("values") ||
          !entry.at("values").is_object())
      {
        entry["schema_version"] = manifest.settings.schema_version;
        entry["values"] = normalized;
        if (changed)
        {
          *changed = true;
        }
      }
      return entry.value("values", nlohmann::json::object());
    }

    std::optional<integrations::PluginManifest> FindPluginManifest(
        const std::vector<integrations::PluginManifest> &manifests,
        const std::string &plugin_id)
    {
      for (const auto &manifest : manifests)
      {
        if (manifest.plugin_id == plugin_id)
        {
          return manifest;
        }
      }
      return std::nullopt;
    }

    // ---------------- Render backend settings ----------------

    std::string NormalizeRenderBackend(std::string v)
    {
      v = util::ToLowerAscii(std::move(v));
      v = TrimWhitespace(std::move(v));
      return v;
    }

    bool IsValidRenderBackend(const std::string &v)
    {
      // Supported values exposed to UI.
      return v == "auto" || v == "d3d11on12" || v == "gl" || v == "safe";
    }

    std::string GetEffectiveRenderBackendFromCommandLine()
    {
      auto cmd = CefCommandLine::GetGlobalCommandLine();
      if (!cmd)
      {
        return "unknown";
      }
      // Safe mode has priority.
      if (cmd->HasSwitch("disable-gpu") || cmd->HasSwitch("disable-gpu-compositing"))
      {
        return "safe";
      }
      if (cmd->HasSwitch("use-angle"))
      {
        auto v = cmd->GetSwitchValue("use-angle").ToString();
        v = NormalizeRenderBackend(std::move(v));
        if (v.empty())
        {
          return "default";
        }
        return v;
      }
      return "default";
    }

    bool Dx12RuntimePresent()
    {
#ifdef _WIN32
      // Lightweight check: DX12 runtime DLL + entrypoint present.
      HMODULE mod = ::LoadLibraryW(L"d3d12.dll");
      if (!mod)
      {
        return false;
      }
      const auto proc = ::GetProcAddress(mod, "D3D12CreateDevice");
      ::FreeLibrary(mod);
      return proc != nullptr;
#else
      return false;
#endif
    }

    std::string GetRecommendedRenderBackend()
    {
      // Based on your empirical results:
      // - d3d11 is bad
      // - gl is good
      // - d3d11on12 is good (when DX12 runtime exists)
      return Dx12RuntimePresent() ? "d3d11on12" : "gl";
    }

    SettingsPluginStorageDeps MakeSettingsPluginStorageDeps()
    {
      SettingsPluginStorageDeps deps;
      deps.load_ui_settings = [](bool *normalized_changed)
      {
        return LoadUiSettings(normalized_changed);
      };
      deps.write_ui_settings = [](const nlohmann::json &settings, std::string *error)
      {
        return WriteUiSettings(settings, error);
      };
      deps.build_storage_governance_json = [](const nlohmann::json &settings)
      {
        return BuildStorageGovernanceJson(settings);
      };
      deps.build_storage_usage_json = [](const std::filesystem::path &appdata_dir)
      {
        return BuildStorageUsageJson(appdata_dir);
      };
      deps.ensure_plugin_settings_values = [](nlohmann::json *settings,
                                             const integrations::PluginManifest &manifest,
                                             bool *changed)
      {
        return EnsurePluginSettingsValues(settings, manifest, changed);
      };
      deps.find_plugin_manifest = [](
                                      const std::vector<integrations::PluginManifest> &manifests,
                                      const std::string &plugin_id)
      {
        return FindPluginManifest(manifests, plugin_id);
      };
      deps.normalize_render_backend = [](std::string value)
      {
        return NormalizeRenderBackend(std::move(value));
      };
      deps.is_valid_render_backend = [](const std::string &value)
      {
        return IsValidRenderBackend(value);
      };
      deps.get_effective_render_backend_from_command_line = []()
      {
        return GetEffectiveRenderBackendFromCommandLine();
      };
      deps.dx12_runtime_present = []()
      {
        return Dx12RuntimePresent();
      };
      deps.get_recommended_render_backend = []()
      {
        return GetRecommendedRenderBackend();
      };
      return deps;
    }

    CapabilityHandlerDeps MakeCapabilityHandlerDeps(MainWindow *main_window)
    {
      CapabilityHandlerDeps deps;
      deps.load_ui_settings = [](bool *normalized_changed)
      {
        return LoadUiSettings(normalized_changed);
      };
      deps.write_ui_settings = [](const nlohmann::json &settings, std::string *error)
      {
        return WriteUiSettings(settings, error);
      };
      deps.ensure_plugin_settings_values = [](nlohmann::json *settings,
                                             const integrations::PluginManifest &manifest,
                                             bool *changed)
      {
        return EnsurePluginSettingsValues(settings, manifest, changed);
      };
      deps.find_plugin_manifest = [](
                                        const std::vector<integrations::PluginManifest> &manifests,
                                        const std::string &plugin_id)
      {
        return FindPluginManifest(manifests, plugin_id);
      };
      deps.normalize_render_backend = [](std::string value)
      {
        return NormalizeRenderBackend(std::move(value));
      };
      deps.is_valid_render_backend = [](const std::string &value)
      {
        return IsValidRenderBackend(value);
      };
      deps.build_storage_governance_json = [](const nlohmann::json &settings)
      {
        return BuildStorageGovernanceJson(settings);
      };
      deps.build_storage_usage_json = [](const std::filesystem::path &appdata_dir)
      {
        return BuildStorageUsageJson(appdata_dir);
      };
      deps.get_effective_render_backend_from_command_line = []()
      {
        return GetEffectiveRenderBackendFromCommandLine();
      };
      deps.dx12_runtime_present = []()
      {
        return Dx12RuntimePresent();
      };
      deps.get_recommended_render_backend = []()
      {
        return GetRecommendedRenderBackend();
      };
      deps.now_unix_ms = []()
      {
        return NowUnixMs();
      };
      deps.get_store_worker = [main_window]()
      {
        return main_window ? main_window->store_worker() : std::shared_ptr<store::StoreWorker>();
      };
      deps.apply_world_action = [](aw::store::StoreApi &api, const nlohmann::json &action)
      {
        return ApplyWorldAction(api, action);
      };
      deps.append_world_audit = [](const std::string &kind,
                                   const std::string &run_id,
                                   const nlohmann::json &payload)
      {
        AppendWorldAudit(kind, run_id, payload);
      };
      deps.append_agent_audit = [](const nlohmann::json &settings,
                                   const std::string &kind,
                                   const nlohmann::json &payload)
      {
        AppendAgentAudit(settings, kind, payload);
      };
      deps.detach_deleted_pane = [main_window](const std::string &pane_id)
      {
        PostToUi([main_window, pane_id]()
                 {
          if (!main_window || !main_window->live_manager()) {
            return;
          }
          std::string detach_err;
          if (!main_window->live_manager()->Detach(pane_id, &detach_err) &&
              !detach_err.empty()) {
            spdlog::warn("capability agent.node.delete detach fallback failed pane_id={} error={}",
                         pane_id,
                         detach_err);
          } });
      };
      return deps;
    }

    EnvHandlerDeps MakeEnvHandlerDeps(MainWindow *main_window)
    {
      EnvHandlerDeps deps;
      deps.get_store_worker = [main_window]()
      {
        return main_window ? main_window->store_worker() : std::shared_ptr<store::StoreWorker>();
      };
      deps.environment_to_json = [](const aw::store::EnvironmentRow &row)
      {
        return EnvironmentRowToJson(row);
      };
      deps.pane_env_binding_to_json = [](const aw::store::PaneEnvBindingRow &row)
      {
        return PaneEnvBindingRowToJson(row);
      };
      return deps;
    }

    DesktopGraphHandlerDeps MakeDesktopGraphHandlerDeps(MainWindow *main_window)
    {
      DesktopGraphHandlerDeps deps;
      deps.get_store_worker = [main_window]()
      {
        return main_window ? main_window->store_worker() : std::shared_ptr<store::StoreWorker>();
      };
      deps.build_world_state_response = [](aw::store::StoreApi &api, const std::string &requested_workspace_id)
      {
        return BuildWorldStateResponse(api, requested_workspace_id);
      };
      deps.apply_world_action = [](aw::store::StoreApi &api, const nlohmann::json &action)
      {
        return ApplyWorldAction(api, action);
      };
      deps.append_world_audit = [](const std::string &kind,
                                   const std::string &run_id,
                                   const nlohmann::json &payload)
      {
        AppendWorldAudit(kind, run_id, payload);
      };
      return deps;
    }

    LiveBrowserHandlerDeps MakeLiveBrowserHandlerDeps(MainWindow *main_window)
    {
      LiveBrowserHandlerDeps deps;
      deps.main_window = main_window;
      deps.load_ui_settings = []()
      {
        return LoadUiSettings();
      };
      deps.is_storage_degraded_mode = [](const nlohmann::json &settings)
      {
        return IsStorageDegradedMode(settings);
      };
      deps.post_to_ui = [](std::function<void()> fn)
      {
        PostToUi(std::move(fn));
      };
      deps.post_delayed_to_ui = [](int delay_ms, std::function<void()> fn)
      {
        PostDelayedToUi(delay_ms, std::move(fn));
      };
      return deps;
    }

    ShareTemplateHandlerDeps MakeShareTemplateHandlerDeps(MainWindow *main_window)
    {
      ShareTemplateHandlerDeps deps;
      deps.main_window = main_window;
      deps.post_to_ui = [](std::function<void()> fn)
      {
        PostToUi(std::move(fn));
      };
      return deps;
    }

    WorkspaceHandlerDeps MakeWorkspaceHandlerDeps(MainWindow *main_window)
    {
      WorkspaceHandlerDeps deps;
      deps.main_window = main_window;
      deps.load_ui_settings = []()
      {
        return LoadUiSettings();
      };
      deps.write_ui_settings = [](const nlohmann::json &settings, std::string *error)
      {
        return WriteUiSettings(settings, error);
      };
      deps.now_unix_ms = []()
      {
        return NowUnixMs();
      };
      deps.now_iso_utc = []()
      {
        return NowIsoUtc();
      };
      deps.build_workspace_layout_state = [main_window]()
      {
        return BuildWorkspaceLayoutState(*main_window);
      };
      deps.workspace_row_to_json = [](const aw::store::WorkspaceRow &row)
      {
        return WorkspaceRowToJson(row);
      };
      deps.block_with_props_to_json = [](const aw::store::BlockWithProperties &row)
      {
        return BlockWithPropertiesToJson(row);
      };
      deps.log_event_row_to_json = [](const aw::store::LogEventIndexRow &row)
      {
        return LogEventRowToJson(row);
      };
      deps.run_summary_to_json = [](const aw::store::BlockWithProperties &row)
      {
        return RunSummaryToJson(row);
      };
      deps.schema_row_to_json = [](const aw::store::SchemaRow &row)
      {
        return SchemaRowToJson(row);
      };
      deps.view_row_to_json = [](const aw::store::ViewRow &row)
      {
        return ViewRowToJson(row);
      };
      deps.parse_run_cursor = [](const nlohmann::json &cursor, std::string *error)
      {
        return ParseRunCursor(cursor, error);
      };
      deps.run_cursor_to_json = [](const aw::store::QueryCursor &cursor)
      {
        return RunCursorToJson(cursor);
      };
      deps.parse_view_cursor = [](const nlohmann::json &cursor, std::string *error)
      {
        return ParseViewCursor(cursor, error);
      };
      deps.view_cursor_to_json = [](const aw::store::QueryCursor &cursor)
      {
        return ViewCursorToJson(cursor);
      };
      deps.parse_event_cursor = [](const nlohmann::json &cursor, std::string *error)
      {
        return ParseEventCursor(cursor, error);
      };
      deps.event_cursor_to_json = [](const aw::store::LogEventQueryCursor &cursor)
      {
        return EventCursorToJson(cursor);
      };
      deps.parse_property_map = [](const nlohmann::json &input, aw::store::PropertyMap *out, std::string *error)
      {
        return ParsePropertyMap(input, out, error);
      };
      return deps;
    }

    SnapshotHandlerDeps MakeSnapshotHandlerDeps(MainWindow *main_window);

    void LogSnapshotRestore(const std::string &level,
                            const std::string &kind,
                            const std::string &url,
                            nlohmann::json payload)
    {
      nlohmann::json entry;
      entry["ts"] = NowIsoUtc();
      entry["level"] = level;
      entry["kind"] = kind;
      entry["run_id"] = "snapshot_restore";
      entry["origin"] = ExtractOriginFromUrl(url);
      entry["url"] = url;
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload.is_null() ? nlohmann::json::object() : payload;
      audit::GlobalActionLog().Append(entry);
    }

    struct SnapshotCaptureContext : public std::enable_shared_from_this<SnapshotCaptureContext>
    {
      MainWindow *main_window = nullptr;
      std::shared_ptr<store::StoreWorker> worker;
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback;
      std::function<bool()> is_query_canceled;
      std::function<void()> forget_query_cancellation;
      std::string note;

      int total_budget_ms = 1500;
      int per_panel_budget_ms = 250;
      bool finished = false;
      bool panel_pending = false;

      nlohmann::json payload = nlohmann::json::object();
      nlohmann::json web_state = nlohmann::json::object();

      void Start()
      {
        // IMPORTANT: This context must stay alive until it calls Finish() and
        // schedules the async DB work. Otherwise the UI promise never resolves
        // and the UI appears "hung".
        const auto self = shared_from_this();
        if (!main_window)
        {
          PostFailure(callback, 500, "snapshot: main_window missing");
          return;
        }
        if (!worker)
        {
          PostFailure(callback, 409, "snapshot: store worker unavailable");
          return;
        }

        payload["snapshot_version"] = "0.1";
        payload["created_at_ms"] = NowUnixMs();
        payload["kind"] = "manual";
        payload["reason"] = "manual_freeze";
        payload["workspace_id"] = integrations::kWorkspaceRootBlockId;
        payload["layout"] = BuildWorkspaceLayoutState(*main_window);

        web_state["block_id"] = kWorkspaceWebPanelId;

        const auto pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        const auto web = GetLiveBrowser(main_window, pane_id);
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        const std::string url =
            web ? web->GetMainFrame()->GetURL().ToString() : std::string();
        web_state["url"] = url;

        PostDelayedToUi(total_budget_ms, [self]()
                        { self->OnTotalTimeout(); });

        if (!web || !devtools)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"web_panel_unavailable"});
          Finish();
          return;
        }
        if (!IsHttpUrl(url))
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"scheme_disallowed"});
          Finish();
          return;
        }

        panel_pending = true;
        PostDelayedToUi(per_panel_budget_ms, [self]()
                        { self->OnPanelTimeout(); });

        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight, t: document.title})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        devtools->Execute(
            "Runtime.evaluate", p,
            [self](bool ok, const nlohmann::json &eval_payload, const std::string &error)
            { self->OnPanelResult(ok, eval_payload, error); });
      }

      void OnTotalTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"capture_timeout"});
        Finish();
      }

      void OnPanelTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"evaluate_timeout"});
        Finish();
      }

      void OnPanelResult(bool ok, const nlohmann::json &eval_payload,
                         const std::string &error)
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["captured_at_ms"] = NowUnixMs();
        if (!ok)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({error});
          Finish();
          return;
        }

        const auto value =
            eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
        if (!value.is_object())
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({"invalid_eval_result"});
          Finish();
          return;
        }

        const double y = value.value("y", 0.0);
        const double h = value.value("h", 0.0);
        const double vh = value.value("vh", 0.0);
        const std::string title = value.value("t", "");
        if (!title.empty())
        {
          web_state["title"] = title;
        }
        if (vh > 0.0)
        {
          web_state["viewport_h"] = vh;
        }
        if (h > 0.0)
        {
          web_state["content_h"] = h;
        }

        const double denom = std::max(1.0, h - vh);
        const double ratio = std::clamp(y / denom, 0.0, 1.0);
        web_state["scroll_ratio"] = ratio;
        web_state["scroll_y"] = y;
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;

        payload["web_states"] = nlohmann::json::array({web_state});

        integrations::SnapshotCreateParams params;
        params.title = "Manual Snapshot";
        params.kind = "manual";
        params.reason = "manual_freeze";
        if (!note.empty())
        {
          params.note = note;
        }
        params.pinned = false;
        params.payload = payload;

        auto future = worker->Post([params](store::StoreApi &api)
                                   {
      integrations::SnapshotRecord record;
      std::string err;
      if (!integrations::CreateSnapshotBlock(api, params, &record, &err)) {
        return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["snapshot_id"] = record.snapshot_id;
      return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future), is_query_canceled,
                           forget_query_cancellation);
      }
    };

    struct FreezeNowContext : public std::enable_shared_from_this<FreezeNowContext>
    {
      MainWindow *main_window = nullptr;
      std::shared_ptr<store::StoreWorker> worker;
      std::string op_id;
      std::string note;

      int total_budget_ms = 10 * 1000;
      int per_panel_budget_ms = 10 * 1000;
      int write_budget_ms = 10 * 1000;
      bool finished = false;
      bool panel_pending = false;

      nlohmann::json payload = nlohmann::json::object();
      nlohmann::json web_state = nlohmann::json::object();

      void Start()
      {
        const auto self = shared_from_this();
        if (!main_window)
        {
          return;
        }
        if (!worker)
        {
          main_window->op_manager().Fail(op_id, 409, "store worker unavailable",
                                         "Freeze failed");
          return;
        }

        main_window->op_manager().UpdateMessage(op_id, "Capturing workspace state...");

        payload["snapshot_version"] = "0.1";
        payload["created_at_ms"] = NowUnixMs();
        payload["kind"] = "manual";
        payload["reason"] = "manual_freeze";
        payload["workspace_id"] = integrations::kWorkspaceRootBlockId;
        payload["layout"] = BuildWorkspaceLayoutState(*main_window);

        web_state["block_id"] = kWorkspaceWebPanelId;

        const auto pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        const auto web = GetLiveBrowser(main_window, pane_id);
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        const std::string url =
            web ? web->GetMainFrame()->GetURL().ToString() : std::string();
        web_state["url"] = url;

        if (!web || !devtools)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"web_panel_unavailable"});
          Finish();
          return;
        }
        if (!IsHttpUrl(url))
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"scheme_disallowed"});
          Finish();
          return;
        }

        panel_pending = true;
        main_window->op_manager().UpdateMessage(op_id, "Capturing WebPanel scroll...");

        // Only schedule watchdog timers when we're actually waiting on DevTools.
        PostDelayedToUi(total_budget_ms, [self]()
                        { self->OnTotalTimeout(); });
        PostDelayedToUi(per_panel_budget_ms, [self]()
                        { self->OnPanelTimeout(); });

        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight, t: document.title})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        devtools->Execute(
            "Runtime.evaluate", p,
            [self](bool ok, const nlohmann::json &eval_payload,
                   const std::string &error)
            {
              self->OnPanelResult(ok, eval_payload, error);
            });
      }

      void OnTotalTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"capture_timeout"});
        Finish();
      }

      void OnPanelTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"evaluate_timeout"});
        Finish();
      }

      void OnPanelResult(bool ok, const nlohmann::json &eval_payload,
                         const std::string &error)
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["captured_at_ms"] = NowUnixMs();
        if (!ok)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({error});
          Finish();
          return;
        }

        const auto value =
            eval_payload.value("result", nlohmann::json::object())
                .value("value", nlohmann::json());
        if (!value.is_object())
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({"invalid_eval_result"});
          Finish();
          return;
        }

        const double y = value.value("y", 0.0);
        const double h = value.value("h", 0.0);
        const double vh = value.value("vh", 0.0);
        const std::string title = value.value("t", "");
        if (!title.empty())
        {
          web_state["title"] = title;
        }
        if (vh > 0.0)
        {
          web_state["viewport_h"] = vh;
        }
        if (h > 0.0)
        {
          web_state["content_h"] = h;
        }

        const double denom = std::max(1.0, h - vh);
        const double ratio = std::clamp(y / denom, 0.0, 1.0);
        web_state["scroll_ratio"] = ratio;
        web_state["scroll_y"] = y;
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;
        payload["web_states"] = nlohmann::json::array({web_state});

        integrations::SnapshotCreateParams params;
        params.title = "Manual Snapshot";
        params.kind = "manual";
        params.reason = "manual_freeze";
        if (!note.empty())
        {
          params.note = note;
        }
        params.pinned = false;
        params.payload = payload;

        main_window->op_manager().UpdateMessage(op_id, "Writing snapshot...");

        auto future = worker->Post([params](store::StoreApi &api)
                                   {
          integrations::SnapshotRecord record;
          std::string err;
          if (!integrations::CreateSnapshotBlock(api, params, &record, &err))
          {
            return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
          }
          nlohmann::json resp;
          resp["snapshot_id"] = record.snapshot_id;
          resp["created_at_ms"] = record.created_at_ms;
            resp["payload"] = {
              {"payload_ref", record.payload_info.payload_ref},
              {"payload_digest", record.payload_info.payload_digest},
              {"payload_size", record.payload_info.payload_size}};
          return OkResponse(resp); });

        std::thread([self = shared_from_this(), future = std::move(future)]() mutable
                    {
          IpcResponse resp;
          try
          {
            const auto status =
                future.wait_for(std::chrono::milliseconds(self->write_budget_ms));
            if (status != std::future_status::ready)
            {
              resp = ErrorResponse(504, "timeout writing snapshot");
            }
            else
            {
              resp = future.get();
            }
          }
          catch (const std::exception &e)
          {
            resp = ErrorResponse(500, e.what());
          }

          if (resp.ok)
          {
            nlohmann::json details;
            try
            {
              details = util::ParseJsonStrict(resp.payload);
            }
            catch (...)
            {
              details = nlohmann::json::object();
            }
            spdlog::info("FreezeSnapshot completed op_id={} snapshot_id={}",
                         self->op_id,
                         details.value("snapshot_id", std::string("")));
            self->main_window->op_manager().Succeed(self->op_id, "Freeze complete", details);
          }
          else
          {
            spdlog::error("FreezeSnapshot failed op_id={} code={} error={}", self->op_id,
                          resp.error_code, resp.error);
            nlohmann::json d;
            d["stage"] = "write_snapshot";
            d["web_state"] = self->web_state;
            self->main_window->op_manager().Fail(self->op_id, resp.error_code,
                                                 resp.error, "Freeze failed", d);
          } })
            .detach();
      }
    };

    struct SnapshotLoadResult
    {
      bool ok = false;
      std::string error;
      std::string snapshot_id;
      nlohmann::json payload;
      bool digest_mismatch = false;
    };

    std::optional<std::string> ReadPropText(const store::PropertyMap &props,
                                            const std::string &key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::nullopt;
      }
      try
      {
        const auto parsed = util::ParseJsonStrict(it->second.value_json);
        if (parsed.is_string())
        {
          return parsed.get<std::string>();
        }
      }
      catch (...)
      {
      }
      return std::nullopt;
    }

    SnapshotLoadResult LoadSnapshotPayload(store::StoreApi &api,
                                           const std::string &snapshot_id)
    {
      SnapshotLoadResult out;
      out.snapshot_id = snapshot_id;
      std::string err;
      const auto block = api.GetBlock(snapshot_id, &err);
      if (!block)
      {
        out.error = err.empty() ? "snapshot not found" : err;
        return out;
      }
      const auto payload_ref = ReadPropText(block->properties, "_payload_ref");
      if (!payload_ref || payload_ref->empty())
      {
        out.error = "snapshot missing _payload_ref";
        return out;
      }
      const auto payload_digest = ReadPropText(block->properties, "_payload_digest");

      std::string payload_raw;
      if (!integrations::ReadSnapshotPayloadFile(*payload_ref, &payload_raw, &err))
      {
        out.error = err.empty() ? "failed to read snapshot payload" : err;
        return out;
      }

      try
      {
        out.payload = util::ParseJsonStrict(payload_raw);
      }
      catch (const std::exception &e)
      {
        out.error = e.what();
        return out;
      }

      if (payload_digest && !payload_digest->empty())
      {
        const auto actual = util::Sha256Hex(payload_raw);
        if (!actual.empty() && actual != *payload_digest)
        {
          out.digest_mismatch = true;
        }
      }

      out.ok = true;
      return out;
    }

    struct RestoreWebState
    {
      std::string block_id;
      std::string url;
      std::optional<double> scroll_ratio;
      std::optional<double> scroll_y;
    };

    struct RestoreWebResult
    {
      std::string block_id;
      std::string url;
      bool navigated_ok = false;
      bool wait_ok = false;
      bool scrolled_ok = false;
      std::vector<std::string> errors;
    };

    struct SnapshotRestoreContext : public std::enable_shared_from_this<SnapshotRestoreContext>
    {
      MainWindow *main_window = nullptr;
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback;
      std::string snapshot_id;
      nlohmann::json payload;
      bool digest_mismatch = false;

      RestoreWebState target;
      RestoreWebResult result;
      bool layout_ok = true;
      std::vector<std::string> layout_errors;
      std::string pane_id;

      bool finished = false;
      int64_t restore_started_at_ms = 0;
      bool ready_ok = false;
      bool stable_ok = false;
      int stable_count = 0;
      double last_scroll_height = -1.0;
      std::chrono::steady_clock::time_point deadline;
      std::chrono::steady_clock::time_point ready_deadline;
      std::chrono::steady_clock::time_point stable_deadline;
      std::chrono::steady_clock::time_point web_start;

      void Start()
      {
        if (!main_window)
        {
          PostFailure(callback, 500, "restore: main_window missing");
          return;
        }
        pane_id = SelectLivePaneId(main_window, nlohmann::json::object());

        restore_started_at_ms = NowUnixMs();
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        LogSnapshotRestore("info", "snapshot_restore_start", "",
                           {{"snapshot_id", snapshot_id},
                            {"digest_mismatch", digest_mismatch}});

        ApplyLayout();
        if (!SelectWebTarget())
        {
          const std::string reason =
              layout_errors.empty() ? "web_states_missing" : layout_errors.back();
          FinishWithoutTarget(reason);
          return;
        }
        StartWebRestore();
      }

      void ApplyLayout()
      {
        const auto layout = payload.value("layout", nlohmann::json());
        if (!layout.is_object())
        {
          layout_ok = false;
          layout_errors.push_back("layout_missing");
        }
        if (digest_mismatch)
        {
          layout_errors.push_back("payload_digest_mismatch");
        }
      }

      bool SelectWebTarget()
      {
        const auto states = payload.value("web_states", nlohmann::json::array());
        if (!states.is_array() || states.empty())
        {
          layout_errors.push_back("web_states_missing");
          return false;
        }
        std::optional<nlohmann::json> chosen;
        for (const auto &item : states)
        {
          if (!item.is_object())
            continue;
          const std::string block_id = item.value("block_id", "");
          if (block_id == kWorkspaceWebPanelId)
          {
            chosen = item;
            break;
          }
          if (!chosen)
          {
            chosen = item;
          }
        }
        if (!chosen || !chosen->is_object())
        {
          layout_errors.push_back("web_states_invalid");
          return false;
        }
        target.block_id = chosen->value("block_id", kWorkspaceWebPanelId);
        target.url = chosen->value("url", "");
        if (chosen->contains("scroll_ratio") && (*chosen)["scroll_ratio"].is_number())
        {
          target.scroll_ratio = (*chosen)["scroll_ratio"].get<double>();
        }
        if (chosen->contains("scroll_y") && (*chosen)["scroll_y"].is_number())
        {
          target.scroll_y = (*chosen)["scroll_y"].get<double>();
        }
        return true;
      }

      void FinishWithoutTarget(const std::string &reason)
      {
        result.block_id = kWorkspaceWebPanelId;
        result.url.clear();
        result.navigated_ok = false;
        result.wait_ok = false;
        result.scrolled_ok = false;
        result.errors.push_back(reason);
        web_start = std::chrono::steady_clock::now();

        LogSnapshotRestore("info", "snapshot_restore_web_start", result.url,
                           {{"snapshot_id", snapshot_id},
                            {"block_id", result.block_id},
                            {"url", result.url}});

        FinishWeb();
      }

      void StartWebRestore()
      {
        result.block_id = target.block_id;
        result.url = target.url;
        web_start = std::chrono::steady_clock::now();
        if (pane_id.empty())
        {
          pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        }

        LogSnapshotRestore("info", "snapshot_restore_web_start", target.url,
                           {{"snapshot_id", snapshot_id},
                            {"block_id", target.block_id},
                            {"url", target.url}});

        if (target.url.empty())
        {
          result.errors.push_back("missing_url");
          FinishWeb();
          return;
        }

        main_window->LoadUrlInWebPanel(target.url);
        result.navigated_ok = true;

        if (!IsHttpUrl(target.url))
        {
          ready_ok = true;
          stable_ok = true;
          result.scrolled_ok = false;
          result.errors.push_back("scheme_disallowed");
          FinishWeb();
          return;
        }

        ready_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        stable_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        WaitForReadyState();
      }

      bool CheckGlobalTimeout(const char *reason)
      {
        if (finished)
        {
          return true;
        }
        if (std::chrono::steady_clock::now() <= deadline)
        {
          return false;
        }
        result.errors.push_back(reason);
        FinishWeb();
        return true;
      }

      void EvalWithTimeout(const nlohmann::json &params,
                           int timeout_ms,
                           std::function<void(bool ok, const nlohmann::json &payload,
                                              const std::string &error)>
                               cb)
      {
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        if (!devtools)
        {
          cb(false, nlohmann::json::object(), "devtools_unavailable");
          return;
        }
        auto done = std::make_shared<bool>(false);
        PostDelayedToUi(timeout_ms, [weak = weak_from_this(), done, cb]()
                        {
      if (!weak.lock() || *done) {
        return;
      }
      *done = true;
      cb(false, nlohmann::json::object(), "eval_timeout"); });
        devtools->Execute(
            "Runtime.evaluate", params,
            [weak = weak_from_this(), done, cb](bool ok, const nlohmann::json &eval_payload,
                                                const std::string &error)
            {
              if (!weak.lock() || *done)
              {
                return;
              }
              *done = true;
              cb(ok, eval_payload, error);
            });
      }

      void WaitForReadyState()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        if (std::chrono::steady_clock::now() > ready_deadline)
        {
          ready_ok = false;
          result.errors.push_back("ready_timeout");
          WaitForScrollStable();
          return;
        }

        nlohmann::json p;
        p["expression"] = "document.readyState";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 500,
            [weak = weak_from_this()](bool ok, const nlohmann::json &eval_payload,
                                      const std::string &)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                PostDelayedToUi(200, [weak]()
                                {
              if (auto self2 = weak.lock()) {
                self2->WaitForReadyState();
              } });
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              if (value.is_string() && value.get<std::string>() == "complete")
              {
                self->ready_ok = true;
                self->WaitForScrollStable();
                return;
              }
              PostDelayedToUi(200, [weak]()
                              {
            if (auto self2 = weak.lock()) {
              self2->WaitForReadyState();
            } });
            });
      }

      void WaitForScrollStable()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        if (std::chrono::steady_clock::now() > stable_deadline)
        {
          stable_ok = false;
          result.errors.push_back("scroll_height_timeout");
          ApplyScroll();
          return;
        }

        nlohmann::json p;
        p["expression"] = "document.documentElement.scrollHeight";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 500,
            [weak = weak_from_this()](bool ok, const nlohmann::json &eval_payload,
                                      const std::string &)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                PostDelayedToUi(200, [weak]()
                                {
              if (auto self2 = weak.lock()) {
                self2->WaitForScrollStable();
              } });
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              const double height = value.is_number() ? value.get<double>() : -1.0;
              if (height > 0.0 && height == self->last_scroll_height)
              {
                self->stable_count++;
              }
              else
              {
                self->stable_count = 1;
                self->last_scroll_height = height;
              }
              if (self->stable_count >= 3)
              {
                self->stable_ok = true;
                self->ApplyScroll();
                return;
              }
              PostDelayedToUi(200, [weak]()
                              {
            if (auto self2 = weak.lock()) {
              self2->WaitForScrollStable();
            } });
            });
      }

      void ApplyScroll()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        const bool has_scroll_y = target.scroll_y && *target.scroll_y >= 0.0;
        const double ratio = target.scroll_ratio.value_or(0.0);

        nlohmann::json p;
        if (has_scroll_y)
        {
          p["expression"] =
              "(() => { const y=" + std::to_string(*target.scroll_y) +
              "; window.scrollTo(0, y); return {y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight}; })()";
        }
        else
        {
          p["expression"] =
              "(() => { const ratio=" + std::to_string(ratio) +
              "; const h=document.documentElement.scrollHeight; const vh=window.innerHeight; const y=Math.max(0, (h - vh) * ratio); window.scrollTo(0, y); return {y, h, vh}; })()";
        }
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 1000,
            [weak = weak_from_this(), ratio, has_scroll_y](bool ok,
                                                           const nlohmann::json &eval_payload,
                                                           const std::string &error)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                self->result.scrolled_ok = false;
                self->result.errors.push_back(error.empty() ? "scroll_failed" : error);
                self->FinishWeb();
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              double target_y = 0.0;
              if (value.is_object())
              {
                target_y = value.value("y", 0.0);
              }
              self->VerifyScroll(target_y, ratio, has_scroll_y);
            });
      }

      void VerifyScroll(double target_y, double target_ratio, bool has_scroll_y)
      {
        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 1000,
            [weak = weak_from_this(), target_y, target_ratio, has_scroll_y](
                bool ok, const nlohmann::json &eval_payload, const std::string &error)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                self->result.scrolled_ok = false;
                self->result.errors.push_back(error.empty() ? "scroll_verify_failed" : error);
                self->FinishWeb();
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              const double y = value.value("y", 0.0);
              const double h = value.value("h", 0.0);
              const double vh = value.value("vh", 0.0);
              const double denom = std::max(1.0, h - vh);
              const double actual_ratio = std::clamp(y / denom, 0.0, 1.0);
              double expected_ratio = target_ratio;
              if (has_scroll_y && h > 0.0 && vh > 0.0)
              {
                expected_ratio = std::clamp(target_y / denom, 0.0, 1.0);
              }
              const bool ok_y = std::abs(y - target_y) <= 50.0;
              const bool ok_ratio = std::abs(actual_ratio - expected_ratio) <= 0.02;
              self->result.scrolled_ok = ok_y || ok_ratio;
              if (!self->result.scrolled_ok)
              {
                self->result.errors.push_back("scroll_verify_failed");
              }
              self->FinishWeb();
            });
      }

      void FinishWeb()
      {
        if (finished)
        {
          return;
        }
        result.wait_ok = ready_ok && stable_ok;
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - web_start)
                                    .count();
        LogSnapshotRestore(
            "info", "snapshot_restore_web_done", result.url,
            {{"snapshot_id", snapshot_id},
             {"block_id", result.block_id},
             {"url", result.url},
             {"navigated_ok", result.navigated_ok},
             {"wait_ok", result.wait_ok},
             {"scrolled_ok", result.scrolled_ok},
             {"elapsed_ms", elapsed_ms},
             {"errors", result.errors}});
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;
        const int64_t ended_at_ms = NowUnixMs();
        const bool overall_ok =
            layout_ok && result.navigated_ok && result.wait_ok && result.scrolled_ok;

        LogSnapshotRestore(
            "info", "snapshot_restore_done", result.url,
            {{"snapshot_id", snapshot_id},
             {"layout_ok", layout_ok},
             {"overall_ok", overall_ok},
             {"web_count", 1},
             {"errors", layout_errors}});

        nlohmann::json resp;
        resp["ok"] = true;
        resp["snapshot_id"] = snapshot_id;
        resp["started_at_ms"] = restore_started_at_ms;
        resp["ended_at_ms"] = ended_at_ms;
        resp["layout_ok"] = layout_ok;
        resp["layout_errors"] = layout_errors;
        resp["overall_ok"] = overall_ok;
        resp["results"] = nlohmann::json::array();
        resp["results"].push_back(nlohmann::json{
            {"block_id", result.block_id},
            {"url", result.url},
            {"navigated_ok", result.navigated_ok},
            {"wait_ok", result.wait_ok},
            {"scrolled_ok", result.scrolled_ok},
            {"errors", result.errors},
        });

        PostSuccess(callback, util::DumpCanonical(resp));
      }
    };

    SnapshotHandlerDeps MakeSnapshotHandlerDeps(MainWindow *main_window)
    {
      SnapshotHandlerDeps deps;
      deps.load_ui_settings = []()
      {
        return LoadUiSettings();
      };
      deps.is_storage_degraded_mode = [](const nlohmann::json &settings)
      {
        return IsStorageDegradedMode(settings);
      };
      deps.start_workspace_snapshot = [main_window](const std::string &note,
                                                   CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                                   IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!main_window || !worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto ctx = std::make_shared<SnapshotCaptureContext>();
        ctx->main_window = main_window;
        ctx->worker = worker;
        ctx->callback = callback;
        ctx->is_query_canceled = async_deps.is_query_canceled;
        ctx->forget_query_cancellation = async_deps.forget_query_cancellation;
        ctx->note = note;
        ctx->Start();
      };
      deps.start_pane_snapshot = [main_window](const std::string &pane_id,
                                              const std::string &note,
                                              CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                              IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([pane_id, note](aw::store::StoreApi &api)
                                   {
          std::string err;
          const auto node = api.GetDesktopNode(pane_id, &err);
          if (!node || node->node_type != "pane") {
            return ErrorResponse(404, err.empty() ? "pane not found" : err);
          }
          const auto tab_id = node->source_tab_id.value_or(node->node_id);
          nlohmann::json payload = nlohmann::json::object();
          payload["snapshot_version"] = "0.2";
          payload["created_at_ms"] = NowUnixMs();
          payload["kind"] = "manual";
          payload["reason"] = "manual_freeze";
          payload["scope"] = "pane";
          payload["scope_id"] = pane_id;
          payload["pane"] = nlohmann::json{{"pane_id", node->node_id},
                                           {"workspace_id", node->workspace_id},
                                           {"tab_id", tab_id},
                                           {"note", node->note ? nlohmann::json(*node->note) : nlohmann::json("")},
                                           {"x", node->x},
                                           {"y", node->y},
                                           {"w", node->w},
                                           {"h", node->h},
                                           {"z_index", node->z_index},
                                           {"is_focused", node->is_focused}};
          payload["tab"] = nlohmann::json{{"tab_id", tab_id},
                                          {"title_last", node->title ? nlohmann::json(*node->title) : nlohmann::json("")},
                                          {"url_last", node->url ? nlohmann::json(*node->url) : nlohmann::json("")},
                                          {"color", node->color ? nlohmann::json(*node->color) : nlohmann::json("")},
                                          {"resume_state", node->resume_state ? nlohmann::json(*node->resume_state) : nlohmann::json("")},
                                          {"last_scroll", ParseJsonOrNull(node->last_scroll_json)},
                                          {"offline_artifacts", ParseJsonOrNull(node->offline_artifacts_json)}};
          integrations::SnapshotCreateParams create_params;
          create_params.title = "Pane Snapshot";
          create_params.kind = "manual";
          create_params.reason = "manual_freeze";
          if (!note.empty()) create_params.note = note;
          create_params.scope = "pane";
          create_params.scope_id = pane_id;
          create_params.payload = payload;
          integrations::SnapshotRecord record;
          if (!integrations::CreateSnapshotBlock(api, create_params, &record, &err)) {
            return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
          }
          return OkResponse(nlohmann::json{{"ok", true}, {"snapshot_id", record.snapshot_id}, {"scope", "pane"}, {"scope_id", pane_id}}); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      };
      deps.start_freeze_now = [main_window](const std::string &note,
                                           CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        nlohmann::json details;
        details["note"] = note;
        const auto op_id = main_window->op_manager().Start("freeze", "Freeze started", details);
        if (!worker)
        {
          main_window->op_manager().Fail(op_id, 409, "store worker not ready", "Freeze failed");
        }
        else
        {
          auto ctx = std::make_shared<FreezeNowContext>();
          ctx->main_window = main_window;
          ctx->worker = worker;
          ctx->op_id = op_id;
          ctx->note = note;
          ctx->Start();
        }
        callback->Success(aw::util::DumpCanonical(nlohmann::json{{"ok", true}, {"op_id", op_id}}));
      };
      deps.restore_workspace_snapshot = [main_window](const std::string &snapshot_id,
                                                      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([snapshot_id](aw::store::StoreApi &api)
                                   { return LoadSnapshotPayload(api, snapshot_id); });
        std::thread([callback, future = std::move(future), main_window]() mutable
                    {
          SnapshotLoadResult load;
          try {
            load = future.get();
          } catch (const std::exception &e) {
            PostFailure(callback, 500, e.what());
            return;
          }
          if (!load.ok) {
            PostFailure(callback, 500, load.error.empty() ? "failed to load snapshot payload" : load.error);
            return;
          }
          PostToUi([callback, main_window, load = std::move(load)]() mutable {
            auto ctx = std::make_shared<SnapshotRestoreContext>();
            ctx->main_window = main_window;
            ctx->callback = callback;
            ctx->snapshot_id = std::move(load.snapshot_id);
            ctx->payload = std::move(load.payload);
            ctx->digest_mismatch = load.digest_mismatch;
            ctx->Start();
          });
        }).detach();
      };
      deps.list_pane_snapshots = [main_window](const std::string &pane_id,
                                              CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                              IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([pane_id](aw::store::StoreApi &api)
                                   {
          std::string err;
          std::vector<aw::store::RelationRow> rels;
          if (!api.ListRelationsFrom(pane_id, integrations::kPaneSnapshotRelation, &rels, &err)) {
            return ErrorResponse(500, err.empty() ? "ListRelationsFrom failed" : err);
          }
          nlohmann::json rows = nlohmann::json::array();
          for (const auto &rel : rels) {
            const auto block = api.GetBlock(rel.to_id, &err);
            if (!block || block->block.type != "snapshot") continue;
            nlohmann::json row;
            row["snapshot_id"] = block->block.id;
            row["pane_id"] = pane_id;
            row["created_at_ms"] = block->block.created_at_ms;
            row["updated_at_ms"] = block->block.updated_at_ms;
            row["title"] = ReadPropText(block->properties, "_title").value_or("");
            row["kind"] = ReadPropText(block->properties, "_kind").value_or("");
            row["reason"] = ReadPropText(block->properties, "_reason").value_or("");
            row["scope"] = ReadPropText(block->properties, "_scope").value_or("pane");
            rows.push_back(std::move(row));
          }
          return OkResponse(nlohmann::json{{"ok", true}, {"rows", rows}}); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      };
      deps.restore_pane_snapshot = [main_window](const std::string &snapshot_id,
                                                const std::string &target_pane_id,
                                                CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                                IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([snapshot_id, target_pane_id](aw::store::StoreApi &api)
                                   {
          auto load = LoadSnapshotPayload(api, snapshot_id);
          if (!load.ok) {
            return ErrorResponse(500, load.error.empty() ? "failed to load snapshot payload" : load.error);
          }
          std::string err;
          std::string pane_id = target_pane_id;
          if (pane_id.empty()) {
            const auto pane_obj = load.payload.value("pane", nlohmann::json::object());
            if (pane_obj.is_object() && pane_obj.contains("pane_id") && pane_obj.at("pane_id").is_string()) {
              pane_id = pane_obj.at("pane_id").get<std::string>();
            }
          }
          if (pane_id.empty()) return ErrorResponse(400, "pane.restoreSnapshot: missing target pane");
          auto node = api.GetDesktopNode(pane_id, &err);
          if (!node || node->node_type != "pane") return ErrorResponse(404, err.empty() ? "pane not found" : err);
          const auto tab_payload = load.payload.value("tab", nlohmann::json::object());
          if (tab_payload.is_object()) {
            if (tab_payload.contains("title_last") && tab_payload.at("title_last").is_string()) node->title = tab_payload.at("title_last").get<std::string>();
            if (tab_payload.contains("url_last") && tab_payload.at("url_last").is_string()) node->url = tab_payload.at("url_last").get<std::string>();
            if (tab_payload.contains("resume_state") && tab_payload.at("resume_state").is_string()) node->resume_state = tab_payload.at("resume_state").get<std::string>();
            if (tab_payload.contains("last_scroll") && tab_payload.at("last_scroll").is_object()) node->last_scroll_json = aw::util::DumpCanonical(tab_payload.at("last_scroll"));
            if (tab_payload.contains("offline_artifacts") && tab_payload.at("offline_artifacts").is_object()) node->offline_artifacts_json = aw::util::DumpCanonical(tab_payload.at("offline_artifacts"));
          }
          node->state = "open";
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err)) return ErrorResponse(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
          return OkResponse(nlohmann::json{{"ok", true}, {"snapshot_id", snapshot_id}, {"pane_id", pane_id}}); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      };
      deps.pin_snapshot = [main_window](const std::string &snapshot_id,
                                       bool pinned,
                                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                       IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([snapshot_id, pinned](aw::store::StoreApi &api)
                                   {
          std::string err;
          if (!integrations::SetSnapshotPinned(api, snapshot_id, pinned, &err)) {
            return ErrorResponse(500, err.empty() ? "SetSnapshotPinned failed" : err);
          }
          return OkResponse(nlohmann::json{{"ok", true}}); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      };
      deps.delete_snapshot = [main_window](const std::string &snapshot_id,
                                          CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                          IpcAsyncDeps async_deps)
      {
        auto worker = main_window ? main_window->store_worker() : nullptr;
        if (!worker)
        {
          PostFailure(callback, 409, "store worker not ready");
          return;
        }
        auto future = worker->Post([snapshot_id](aw::store::StoreApi &api)
                                   {
          std::string err;
          if (!integrations::DeleteSnapshot(api, snapshot_id, &err)) {
            return ErrorResponse(500, err.empty() ? "DeleteSnapshot failed" : err);
          }
          return OkResponse(nlohmann::json{{"ok", true}}); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      };
      return deps;
    }

    std::optional<nlohmann::json> ParseValueJson(const aw::store::PropertyValue &value)
    {
      try
      {
        return aw::util::ParseJsonStrict(value.value_json);
      }
      catch (...)
      {
        return std::nullopt;
      }
    }

    std::string PropertyString(const aw::store::PropertyMap &props, const char *key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::string();
      }
      if (auto parsed = ParseValueJson(it->second))
      {
        if (parsed->is_string())
        {
          return parsed->get<std::string>();
        }
      }
      return std::string();
    }

    std::optional<int64_t> PropertyInt64(const aw::store::PropertyMap &props, const char *key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::nullopt;
      }
      if (auto parsed = ParseValueJson(it->second))
      {
        if (parsed->is_number_integer())
        {
          return parsed->get<int64_t>();
        }
      }
      return std::nullopt;
    }

    nlohmann::json PropertyMapToJson(const aw::store::PropertyMap &props)
    {
      nlohmann::json out = nlohmann::json::object();
      for (const auto &[key, value] : props)
      {
        out[key] = nlohmann::json{
            {"value_type", value.value_type},
            {"value_json", value.value_json},
        };
      }
      return out;
    }

    nlohmann::json BlockWithPropertiesToJson(const aw::store::BlockWithProperties &row)
    {
      nlohmann::json block;
      block["id"] = row.block.id;
      block["type"] = row.block.type;
      if (row.block.parent_id)
      {
        block["parent_id"] = *row.block.parent_id;
      }
      else
      {
        block["parent_id"] = nullptr;
      }
      block["created_at_ms"] = row.block.created_at_ms;
      block["updated_at_ms"] = row.block.updated_at_ms;

      nlohmann::json out;
      out["block"] = std::move(block);
      out["properties"] = PropertyMapToJson(row.properties);
      return out;
    }

    nlohmann::json RunSummaryToJson(const aw::store::BlockWithProperties &row)
    {
      nlohmann::json out;
      out["run_id"] = row.block.id;
      out["title"] = PropertyString(row.properties, "_title");
      out["status"] = PropertyString(row.properties, "_status");
      out["origin"] = PropertyString(row.properties, "_origin");
      out["url"] = PropertyString(row.properties, "_url");
      if (auto started = PropertyInt64(row.properties, "_started_at"))
      {
        out["started_at"] = *started;
      }
      else
      {
        out["started_at"] = nullptr;
      }
      if (auto ended = PropertyInt64(row.properties, "_ended_at"))
      {
        out["ended_at"] = *ended;
      }
      else
      {
        out["ended_at"] = nullptr;
      }
      out["updated_at"] = row.block.updated_at_ms;
      return out;
    }

    nlohmann::json LogEventRowToJson(const aw::store::LogEventIndexRow &row)
    {
      nlohmann::json out;
      out["event_id"] = row.event_id;
      out["source"] = row.source;
      out["file_path"] = row.file_path;
      out["file_offset"] = row.file_offset;
      out["byte_len"] = row.byte_len;
      out["payload_hash"] = row.payload_hash;
      out["ts_ms"] = row.ts_ms;
      out["event_type"] = row.event_type;
      if (row.run_id)
      {
        out["run_id"] = *row.run_id;
      }
      else
      {
        out["run_id"] = nullptr;
      }
      if (row.event_seq)
      {
        out["event_seq"] = *row.event_seq;
      }
      else
      {
        out["event_seq"] = nullptr;
      }
      if (row.summary)
      {
        out["summary"] = *row.summary;
      }
      else
      {
        out["summary"] = nullptr;
      }
      return out;
    }

    std::optional<aw::store::QueryCursor> ParseRunCursor(const nlohmann::json &cursor,
                                                         std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("updated_at_ms") || !cursor.contains("id"))
      {
        if (error)
          *error = "cursor requires updated_at_ms and id";
        return std::nullopt;
      }
      const auto &updated = cursor.at("updated_at_ms");
      const auto &id = cursor.at("id");
      if (!updated.is_number_integer() || !id.is_string())
      {
        if (error)
          *error = "cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
    }

    nlohmann::json RunCursorToJson(const aw::store::QueryCursor &cursor)
    {
      return nlohmann::json{
          {"updated_at_ms", cursor.updated_at_ms},
          {"id", cursor.id},
      };
    }

    std::optional<aw::store::QueryCursor> ParseViewCursor(const nlohmann::json &cursor,
                                                          std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("updated_at") || !cursor.contains("id"))
      {
        if (error)
          *error = "cursor requires updated_at and id";
        return std::nullopt;
      }
      const auto &updated = cursor.at("updated_at");
      const auto &id = cursor.at("id");
      if (!updated.is_number_integer() || !id.is_string())
      {
        if (error)
          *error = "cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
    }

    nlohmann::json ViewCursorToJson(const aw::store::QueryCursor &cursor)
    {
      return nlohmann::json{
          {"updated_at", cursor.updated_at_ms},
          {"id", cursor.id},
      };
    }

    std::optional<aw::store::LogEventQueryCursor> ParseEventCursor(
        const nlohmann::json &cursor,
        std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "events_cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("ts_ms") || !cursor.contains("event_id"))
      {
        if (error)
          *error = "events_cursor requires ts_ms and event_id";
        return std::nullopt;
      }
      const auto &ts_ms = cursor.at("ts_ms");
      const auto &event_id = cursor.at("event_id");
      if (!ts_ms.is_number_integer() || !event_id.is_string())
      {
        if (error)
          *error = "events_cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::LogEventQueryCursor{ts_ms.get<int64_t>(),
                                            event_id.get<std::string>()};
    }

    nlohmann::json EventCursorToJson(const aw::store::LogEventQueryCursor &cursor)
    {
      return nlohmann::json{
          {"ts_ms", cursor.ts_ms},
          {"event_id", cursor.event_id},
      };
    }

    nlohmann::json ParseJsonOrNull(const std::optional<std::string> &value)
    {
      if (!value || value->empty())
      {
        return nullptr;
      }
      try
      {
        return util::ParseJsonStrict(*value);
      }
      catch (...)
      {
        return nullptr;
      }
    }

    nlohmann::json WorkspaceRowToJson(const aw::store::WorkspaceRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["name"] = row.name;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      out["last_opened_at_ms"] = row.last_opened_at_ms;
      out["is_default"] = row.is_default;
      if (row.layout_version)
      {
        out["layout_version"] = *row.layout_version;
      }
      else
      {
        out["layout_version"] = nullptr;
      }
      out["ui_prefs"] = ParseJsonOrNull(row.ui_prefs_json);
      return out;
    }

    nlohmann::json DesktopNodeRowToJson(const aw::store::DesktopNodeRow &row)
    {
      nlohmann::json out;
      out["node_id"] = row.node_id;
      out["workspace_id"] = row.workspace_id;
      out["node_type"] = row.node_type;
      out["state"] = row.state;
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["note"] = row.note ? nlohmann::json(*row.note) : nlohmann::json(nullptr);
      out["color"] = row.color ? nlohmann::json(*row.color) : nlohmann::json(nullptr);
      out["quick_resume_enabled"] = row.quick_resume_enabled;
      out["resume_state"] =
          row.resume_state ? nlohmann::json(*row.resume_state) : nlohmann::json(nullptr);
      out["last_scroll"] = ParseJsonOrNull(row.last_scroll_json);
      out["offline_artifacts"] = ParseJsonOrNull(row.offline_artifacts_json);
      out["parent_node_id"] =
          row.parent_node_id ? nlohmann::json(*row.parent_node_id) : nlohmann::json(nullptr);
      out["x"] = row.x;
      out["y"] = row.y;
      out["w"] = row.w;
      out["h"] = row.h;
      out["z_index"] = row.z_index;
      out["is_focused"] = row.is_focused;
      out["source_tab_id"] =
          row.source_tab_id ? nlohmann::json(*row.source_tab_id) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json DesktopEdgeRowToJson(const aw::store::DesktopEdgeRow &row)
    {
      nlohmann::json out;
      out["edge_id"] = row.edge_id;
      out["workspace_id"] = row.workspace_id;
      out["from_node_id"] = row.from_node_id;
      out["to_node_id"] = row.to_node_id;
      out["relation_type"] = row.relation_type;
      out["label"] = row.label ? nlohmann::json(*row.label) : nlohmann::json(nullptr);
      out["source_url"] =
          row.source_url ? nlohmann::json(*row.source_url) : nlohmann::json(nullptr);
      out["source_anchor_text"] = row.source_anchor_text
                                      ? nlohmann::json(*row.source_anchor_text)
                                      : nlohmann::json(nullptr);
      out["weakened"] = row.weakened;
      out["broken"] = row.broken;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json FolderItemRowToJson(const aw::store::FolderItemRow &row)
    {
      nlohmann::json out;
      out["folder_id"] = row.folder_id;
      out["item_id"] = row.item_id;
      out["item_order"] = row.item_order;
      out["snapshot_ref"] =
          row.snapshot_ref ? nlohmann::json(*row.snapshot_ref) : nlohmann::json(nullptr);
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json LegacyNodeMapRowToJson(const aw::store::LegacyNodeMapRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["legacy_kind"] = row.legacy_kind;
      out["legacy_id"] = row.legacy_id;
      out["node_id"] = row.node_id;
      out["migrated_at_ms"] = row.migrated_at_ms;
      return out;
    }

    nlohmann::json EnvironmentRowToJson(const aw::store::EnvironmentRow &row)
    {
      nlohmann::json out;
      out["env_id"] = row.env_id;
      out["name"] = row.name;
      out["is_default"] = row.is_default;
      out["metadata"] = ParseJsonOrNull(row.metadata_json);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json PaneEnvBindingRowToJson(const aw::store::PaneEnvBindingRow &row)
    {
      nlohmann::json out;
      out["pane_id"] = row.pane_id;
      out["env_id"] = row.env_id;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    IpcResponse BuildWorldStateResponse(aw::store::StoreApi &api,
                                        const std::string &requested_workspace_id)
    {
      std::string err;
      std::vector<aw::store::WorkspaceRow> workspaces;
      if (!api.ListWorkspaces(&workspaces, &err))
      {
        return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
      }

      std::string workspace_id = requested_workspace_id;
      if (workspace_id.empty())
      {
        const auto settings = LoadUiSettings();
        if (settings.contains("last_workspace_id") &&
            settings.at("last_workspace_id").is_string())
        {
          workspace_id = settings.at("last_workspace_id").get<std::string>();
        }
      }
      if (workspace_id.empty())
      {
        for (const auto &ws : workspaces)
        {
          if (ws.is_default)
          {
            workspace_id = ws.workspace_id;
            break;
          }
        }
      }
      if (workspace_id.empty() && !workspaces.empty())
      {
        workspace_id = workspaces.front().workspace_id;
      }

      if (!workspace_id.empty())
      {
        const auto found = std::any_of(
            workspaces.begin(), workspaces.end(),
            [&](const aw::store::WorkspaceRow &ws)
            { return ws.workspace_id == workspace_id; });
        if (!found)
        {
          workspace_id.clear();
          for (const auto &ws : workspaces)
          {
            if (ws.is_default)
            {
              workspace_id = ws.workspace_id;
              break;
            }
          }
          if (workspace_id.empty() && !workspaces.empty())
          {
            workspace_id = workspaces.front().workspace_id;
          }
        }
      }

      std::vector<aw::store::DesktopNodeRow> nodes;
      std::vector<aw::store::DesktopEdgeRow> edges;
      std::vector<aw::store::LegacyNodeMapRow> legacy_maps;
      nlohmann::json folder_items = nlohmann::json::object();

      if (!workspace_id.empty())
      {
        if (!api.ListDesktopNodes(workspace_id, &nodes, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListDesktopNodes failed" : err);
        }
        if (!api.ListDesktopEdges(workspace_id, &edges, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListDesktopEdges failed" : err);
        }
        if (!api.ListLegacyNodeMappings(workspace_id, &legacy_maps, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListLegacyNodeMappings failed" : err);
        }
        for (const auto &node : nodes)
        {
          if (node.node_type != "folder")
          {
            continue;
          }
          std::vector<aw::store::FolderItemRow> items;
          if (!api.ListFolderItems(node.node_id, &items, &err))
          {
            return ErrorResponse(500, err.empty() ? "ListFolderItems failed" : err);
          }
          folder_items[node.node_id] = nlohmann::json::array();
          for (const auto &item : items)
          {
            folder_items[node.node_id].push_back(FolderItemRowToJson(item));
          }
        }
      }

      nlohmann::json resp;
      resp["ok"] = true;
      resp["contract_version"] = "vnext-1";
      resp["workspaces"] = nlohmann::json::array();
      for (const auto &ws : workspaces)
      {
        resp["workspaces"].push_back(WorkspaceRowToJson(ws));
      }
      resp["workspace_id"] = workspace_id.empty() ? nlohmann::json(nullptr)
                                                  : nlohmann::json(workspace_id);
      resp["nodes"] = nlohmann::json::array();
      for (const auto &node : nodes)
      {
        resp["nodes"].push_back(DesktopNodeRowToJson(node));
      }
      resp["edges"] = nlohmann::json::array();
      for (const auto &edge : edges)
      {
        resp["edges"].push_back(DesktopEdgeRowToJson(edge));
      }
      resp["folder_items"] = folder_items;
      resp["legacy_mappings"] = nlohmann::json::array();
      for (const auto &mapping : legacy_maps)
      {
        resp["legacy_mappings"].push_back(LegacyNodeMapRowToJson(mapping));
      }

      nlohmann::json context = nlohmann::json::object();
      if (!workspace_id.empty())
      {
        context["workspace_id"] = workspace_id;
      }
      auto envelope = aw::engine::contracts::MakeEnvelope(
          "query",
          "world.state",
          aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
          aw::engine::contracts::EnvelopeActor{"system", "world-runtime"},
          std::move(context),
          nlohmann::json{
              {"entity_type", workspace_id.empty() ? "world" : "workspace"},
              {"entity_id", workspace_id.empty() ? nlohmann::json(nullptr)
                                                  : nlohmann::json(workspace_id)},
          },
          std::move(resp),
          nlohmann::json{{"query_name", "world.state.query"}},
          std::nullopt,
          std::nullopt,
          "qry");
      return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
    }

    IpcResponse ApplyWorldAction(aw::store::StoreApi &api, const nlohmann::json &action)
    {
      auto opt_string = [&](const nlohmann::json &obj, const char *key)
          -> std::optional<std::string>
      {
        if (!obj.contains(key) || obj.at(key).is_null())
        {
          return std::nullopt;
        }
        if (!obj.at(key).is_string())
        {
          return std::nullopt;
        }
        return obj.at(key).get<std::string>();
      };

      auto opt_json_string = [&](const nlohmann::json &obj, const char *key,
                                 std::string *error) -> std::optional<std::string>
      {
        if (!obj.contains(key) || obj.at(key).is_null())
        {
          return std::nullopt;
        }
        try
        {
          return aw::util::DumpCanonical(obj.at(key));
        }
        catch (const std::exception &e)
        {
          if (error)
          {
            *error = e.what();
          }
          return std::nullopt;
        }
      };

      const auto action_type = action.value("type", "");
      if (action_type.empty())
      {
        return ErrorResponse(400, "action.type is required");
      }
      if (action.contains("correlation_id") &&
          !action.at("correlation_id").is_null() &&
          !action.at("correlation_id").is_string())
      {
        return ErrorResponse(400, "action.correlation_id must be string or null");
      }
      const auto correlation_id = opt_string(action, "correlation_id");

      std::string err;
      nlohmann::json resp;
      resp["ok"] = true;
      resp["contract_version"] = "vnext-1";
      resp["action_type"] = action_type;
      if (correlation_id)
      {
        resp["correlation_id"] = *correlation_id;
      }

      if (action_type == "node.create")
      {
        const auto workspace_id = action.value("workspace_id", "");
        const auto node_type = action.value("node_type", "pane");
        const auto state = action.value("state", "open");
        if (workspace_id.empty())
        {
          return ErrorResponse(400, "node.create: workspace_id is required");
        }
        aw::store::DesktopNodeRow row;
        if (!api.CreateDesktopNode(
                workspace_id, node_type, state,
                opt_string(action, "title"),
                opt_string(action, "url"),
                opt_string(action, "note"),
                opt_string(action, "color"),
                action.value("quick_resume_enabled", false),
                opt_string(action, "resume_state"),
                opt_json_string(action, "last_scroll", &err),
                opt_json_string(action, "offline_artifacts", &err),
                opt_string(action, "parent_node_id"),
                action.value("x", 0.0),
                action.value("y", 0.0),
                action.value("w", 960.0),
                action.value("h", 640.0),
                action.contains("z_index")
                    ? std::optional<int64_t>(action.value("z_index", 0ll))
                    : std::nullopt,
                action.value("is_focused", false),
                opt_string(action, "source_tab_id"),
                &row, &err))
        {
          return ErrorResponse(500, err.empty() ? "CreateDesktopNode failed" : err);
        }
        resp["node"] = DesktopNodeRowToJson(row);
        return OkResponse(resp);
      }

      if (action_type == "node.update")
      {
        const auto node_id = action.value("node_id", "");
        if (node_id.empty())
        {
          return ErrorResponse(400, "node.update: node_id is required");
        }
        auto row = api.GetDesktopNode(node_id, &err);
        if (!row)
        {
          if (err.empty())
          {
            return ErrorResponse(404, "node not found");
          }
          return ErrorResponse(500, err);
        }

        if (action.contains("state"))
        {
          if (!action.at("state").is_string())
          {
            return ErrorResponse(400, "node.update: state must be string");
          }
          row->state = action.at("state").get<std::string>();
        }
        if (action.contains("node_type"))
        {
          if (!action.at("node_type").is_string())
          {
            return ErrorResponse(400, "node.update: node_type must be string");
          }
          row->node_type = action.at("node_type").get<std::string>();
        }
        if (action.contains("title"))
        {
          row->title = opt_string(action, "title");
        }
        if (action.contains("url"))
        {
          row->url = opt_string(action, "url");
        }
        if (action.contains("note"))
        {
          row->note = opt_string(action, "note");
        }
        if (action.contains("color"))
        {
          row->color = opt_string(action, "color");
        }
        if (action.contains("quick_resume_enabled"))
        {
          if (!action.at("quick_resume_enabled").is_boolean())
          {
            return ErrorResponse(400, "node.update: quick_resume_enabled must be boolean");
          }
          row->quick_resume_enabled = action.at("quick_resume_enabled").get<bool>();
        }
        if (action.contains("resume_state"))
        {
          row->resume_state = opt_string(action, "resume_state");
        }
        if (action.contains("last_scroll"))
        {
          row->last_scroll_json = opt_json_string(action, "last_scroll", &err);
        }
        if (action.contains("offline_artifacts"))
        {
          row->offline_artifacts_json =
              opt_json_string(action, "offline_artifacts", &err);
        }
        if (action.contains("parent_node_id"))
        {
          row->parent_node_id = opt_string(action, "parent_node_id");
        }
        if (action.contains("x"))
        {
          row->x = action.value("x", row->x);
        }
        if (action.contains("y"))
        {
          row->y = action.value("y", row->y);
        }
        if (action.contains("w"))
        {
          row->w = action.value("w", row->w);
        }
        if (action.contains("h"))
        {
          row->h = action.value("h", row->h);
        }
        if (action.contains("z_index"))
        {
          row->z_index = action.value("z_index", row->z_index);
        }
        if (action.contains("is_focused"))
        {
          row->is_focused = action.value("is_focused", row->is_focused);
        }
        if (action.contains("source_tab_id"))
        {
          row->source_tab_id = opt_string(action, "source_tab_id");
        }
        row->updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(*row, &err))
        {
          return ErrorResponse(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
        }
        resp["node"] = DesktopNodeRowToJson(*row);
        return OkResponse(resp);
      }

      if (action_type == "node.delete")
      {
        const auto node_id = action.value("node_id", "");
        if (node_id.empty())
        {
          return ErrorResponse(400, "node.delete: node_id is required");
        }
        auto row = api.GetDesktopNode(node_id, &err);
        if (!row)
        {
          if (err.empty())
          {
            return ErrorResponse(404, "node not found");
          }
          return ErrorResponse(500, err);
        }
        const auto deleted_node = DesktopNodeRowToJson(*row);
        if (!api.DeleteDesktopNode(node_id, &err))
        {
          return ErrorResponse(500, err.empty() ? "DeleteDesktopNode failed" : err);
        }
        resp["deleted_node_id"] = node_id;
        resp["deleted_node"] = deleted_node;
        return OkResponse(resp);
      }

      if (action_type == "edge.create")
      {
        const auto workspace_id = action.value("workspace_id", "");
        const auto from_node_id = action.value("from_node_id", "");
        const auto to_node_id = action.value("to_node_id", "");
        if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
        {
          return ErrorResponse(400, "edge.create: workspace_id/from_node_id/to_node_id required");
        }
        aw::store::DesktopEdgeRow edge;
        if (!api.CreateDesktopEdge(
                workspace_id, from_node_id, to_node_id,
                action.value("relation_type", "reference"),
                opt_string(action, "label"),
                opt_string(action, "source_url"),
                opt_string(action, "source_anchor_text"),
                action.value("weakened", false),
                action.value("broken", false),
                &edge, &err))
        {
          return ErrorResponse(500, err.empty() ? "CreateDesktopEdge failed" : err);
        }
        resp["edge"] = DesktopEdgeRowToJson(edge);
        return OkResponse(resp);
      }

      if (action_type == "edge.update")
      {
        const auto edge_id = action.value("edge_id", "");
        if (edge_id.empty())
        {
          return ErrorResponse(400, "edge.update: edge_id is required");
        }
        auto edge = api.GetDesktopEdge(edge_id, &err);
        if (!edge)
        {
          if (err.empty())
          {
            return ErrorResponse(404, "edge not found");
          }
          return ErrorResponse(500, err);
        }

        if (action.contains("label"))
        {
          edge->label = opt_string(action, "label");
        }
        if (action.contains("source_url"))
        {
          edge->source_url = opt_string(action, "source_url");
        }
        if (action.contains("source_anchor_text"))
        {
          edge->source_anchor_text = opt_string(action, "source_anchor_text");
        }
        if (action.contains("weakened"))
        {
          edge->weakened = action.value("weakened", edge->weakened);
        }
        if (action.contains("broken"))
        {
          edge->broken = action.value("broken", edge->broken);
        }
        edge->updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopEdgeRow(*edge, &err))
        {
          return ErrorResponse(500, err.empty() ? "UpsertDesktopEdgeRow failed" : err);
        }
        resp["edge"] = DesktopEdgeRowToJson(*edge);
        return OkResponse(resp);
      }

      if (action_type == "edge.delete")
      {
        const auto edge_id = action.value("edge_id", "");
        if (edge_id.empty())
        {
          return ErrorResponse(400, "edge.delete: edge_id is required");
        }
        if (!api.DeleteDesktopEdge(edge_id, &err))
        {
          return ErrorResponse(500, err.empty() ? "DeleteDesktopEdge failed" : err);
        }
        resp["deleted_edge_id"] = edge_id;
        return OkResponse(resp);
      }

      return ErrorResponse(400, "unsupported vnext action: " + action_type);
    }

    void AppendWorldAudit(const std::string &kind,
                          const std::string &run_id,
                          const nlohmann::json &payload)
    {
      nlohmann::json entry = nlohmann::json::object();
      entry["ts"] = NowIsoUtc();
      entry["level"] = "audit";
      entry["channel"] = "world";
      entry["kind"] = kind;
      entry["run_id"] = run_id;
      entry["origin"] = "";
      entry["url"] = "";
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload;
      audit::GlobalActionLog().Append(entry);
    }

    void AppendAgentAudit(const nlohmann::json &settings,
                          const std::string &kind,
                          const nlohmann::json &payload)
    {
      auto config = integrations::ParseAgentAuditConfig(settings);
      nlohmann::json entry = nlohmann::json::object();
      entry["ts"] = NowIsoUtc();
      entry["level"] = "audit";
      entry["channel"] = "agent";
      entry["kind"] = kind;
      entry["run_id"] = "agent_api";
      entry["origin"] = "";
      entry["url"] = "";
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload;
      std::string ignored;
      if (!integrations::AppendAuditEntry(config, entry, &ignored))
      {
        spdlog::warn("agent audit append failed: {}", ignored);
      }
    }

    nlohmann::json LivePaneStateToJson(const aw::LivePaneState &state)
    {
      nlohmann::json out;
      out["attached"] = state.attached;
      out["pane_id"] = state.pane_id.empty() ? nullptr : nlohmann::json(state.pane_id);
      out["tab_id"] = state.tab_id.empty() ? nullptr : nlohmann::json(state.tab_id);
      out["url"] = state.url.empty() ? nullptr : nlohmann::json(state.url);
      out["title"] = state.title.empty() ? nullptr : nlohmann::json(state.title);
      out["can_back"] = state.can_back;
      out["can_forward"] = state.can_forward;
      out["loading"] = state.loading;
      out["attached_count"] = state.attached_count;
      out["attach_generation"] = state.attach_generation;
      return out;
    }

    bool ParseLiveBounds(const nlohmann::json &params, CefRect *out, std::string *error)
    {
      const nlohmann::json *source = &params;
      if (params.contains("bounds"))
      {
        if (!params.at("bounds").is_object())
        {
          if (error)
            *error = "bounds must be an object";
          return false;
        }
        source = &params.at("bounds");
      }
      auto read_number = [&](const char *key, bool required) -> std::optional<double>
      {
        if (!source->contains(key))
        {
          return required ? std::optional<double>() : std::optional<double>(0.0);
        }
        const auto &value = source->at(key);
        if (!value.is_number())
        {
          return std::nullopt;
        }
        return value.get<double>();
      };

      const auto x = read_number("x", true);
      const auto y = read_number("y", true);
      auto w = read_number("w", true);
      auto h = read_number("h", true);
      if (!w)
        w = read_number("width", true);
      if (!h)
        h = read_number("height", true);

      if (!x || !y || !w || !h)
      {
        if (error)
          *error = "bounds must include x, y, w, h";
        return false;
      }

      *out = CefRect(static_cast<int>(std::round(*x)),
                     static_cast<int>(std::round(*y)),
                     static_cast<int>(std::round(*w)),
                     static_cast<int>(std::round(*h)));
      return true;
    }

    std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params)
    {
      if (!main_window || !main_window->live_manager())
      {
        return "";
      }
      const auto requested = params.value("pane_id", "");
      if (!requested.empty())
      {
        return requested;
      }
      auto focused = main_window->live_manager()->focused_pane_id();
      if (!focused.empty())
      {
        return focused;
      }
      const auto states = main_window->live_manager()->GetStates();
      if (!states.empty())
      {
        return states.front().pane_id;
      }
      return "";
    }

    CefRefPtr<CefBrowser> GetLiveBrowser(MainWindow *main_window, const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetBrowser(pane_id);
    }

    CefRefPtr<bridge::DevToolsClient> GetLiveDevTools(MainWindow *main_window,
                                                      const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetDevTools(pane_id);
    }

    nlohmann::json SchemaRowToJson(const aw::store::SchemaRow &row)
    {
      nlohmann::json out;
      out["schema_id"] = row.schema_id;
      if (row.name)
      {
        out["name"] = *row.name;
      }
      else
      {
        out["name"] = nullptr;
      }
      out["schema_json"] = row.schema_json;
      return out;
    }

    nlohmann::json ViewRowToJson(const aw::store::ViewRow &row)
    {
      nlohmann::json out;
      out["view_id"] = row.view_id;
      out["schema_id"] = row.schema_id;
      if (row.name)
      {
        out["name"] = *row.name;
      }
      else
      {
        out["name"] = nullptr;
      }
      out["view_type"] = row.view_type;
      out["view_json"] = row.view_json;
      return out;
    }

    bool ParsePropertyMap(const nlohmann::json &input, aw::store::PropertyMap *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "props output is null";
        return false;
      }
      out->clear();
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
          *error = "props must be an object";
        return false;
      }
      for (const auto &item : input.items())
      {
        const auto &value = item.value();
        if (!value.is_object())
        {
          if (error)
            *error = "prop entry must be an object";
          return false;
        }
        if (!value.contains("value_type") || !value.at("value_type").is_string())
        {
          if (error)
            *error = "prop missing value_type";
          return false;
        }
        if (!value.contains("value_json") || !value.at("value_json").is_string())
        {
          if (error)
            *error = "prop missing value_json";
          return false;
        }
        aw::store::PropertyValue prop;
        prop.value_type = value.at("value_type").get<std::string>();
        prop.value_json = value.at("value_json").get<std::string>();
        out->emplace(item.key(), std::move(prop));
      }
      return true;
    }

  } // namespace

  IpcRouter::IpcRouter(MainWindow *main_window) : main_window_(main_window)
  {
    CefMessageRouterConfig config;
    router_ = CefMessageRouterBrowserSide::Create(config);
    router_->AddHandler(this, false);
  }

  bool IpcRouter::OnQuery(CefRefPtr<CefBrowser> /*browser*/,
                          CefRefPtr<CefFrame> /*frame*/,
                          int64_t query_id,
                          const CefString &request,
                          bool /*persistent*/,
                          CefRefPtr<Callback> callback)
  {
    try
    {
      const auto req = util::ParseJsonOrThrow(request.ToString());
      const auto method = req.value("method", "");
      const auto params = req.value("params", nlohmann::json::object());

      using Clock = std::chrono::steady_clock;

      // permanent storage for deleted panes/tabs
      static std::unordered_set<std::string> g_deleted_panes;
      static std::unordered_set<std::string> g_deleted_tabs;

      // temporary storage for recently detached panes
      static std::unordered_map<std::string, Clock::time_point> g_detach_block_until;

      auto Now = []()
      { return Clock::now(); };

      auto CleanupDetachBlocks = [&](Clock::time_point now)
      {
        for (auto it = g_detach_block_until.begin(); it != g_detach_block_until.end();)
        {
          if (it->second <= now)
            it = g_detach_block_until.erase(it);
          else
            ++it;
        }
      };

      auto IsDetachBlocked = [&](const std::string &pane_id) -> bool
      {
        auto it = g_detach_block_until.find(pane_id);
        return it != g_detach_block_until.end() && it->second > Now();
      };

      CleanupDetachBlocks(Now());

      static std::atomic<uint64_t> g_ipc_seq{0};
      const uint64_t ipc_seq = ++g_ipc_seq;
      const auto is_query_canceled = [this, query_id]()
      { return IsQueryCanceled(query_id); };
      const auto forget_query_cancellation = [this, query_id]()
      { ForgetQueryCancellation(query_id); };

      auto GetStrParam = [&](const char *key) -> std::string
      {
        auto it = params.find(key);
        if (it != params.end() && it->is_string())
        {
          return it->get<std::string>();
        }
        return "";
      };

      const std::string requested_pane_id = GetStrParam("pane_id");
      const std::string requested_tab_id = GetStrParam("tab_id");

      if (method == "live.attach" || method == "live.detach" || method == "live.setBounds" ||
          method == "live.navigate" || method == "shell.panes.focus")
      {
        spdlog::info("ipc#{} method={} pane_id={} tab_id={}", ipc_seq, method, requested_pane_id, requested_tab_id);
      }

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
        auto worker = main_window_->store_worker();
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
        StartAsyncResponse(callback, std::move(future), is_query_canceled, forget_query_cancellation);
        return true;
      }

      if (HandleSettingsPluginStorageQuery(
              method, params, callback, MakeSettingsPluginStorageDeps()))
      {
        return true;
      }

      if (HandleCapabilityQuery(
              method,
              params,
              callback,
              IpcAsyncDeps{is_query_canceled, forget_query_cancellation},
              MakeCapabilityHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleEnvQuery(
              method,
              params,
              callback,
              EnvAsyncDeps{is_query_canceled, forget_query_cancellation},
              MakeEnvHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleDesktopGraphQuery(
              method,
              params,
              callback,
              IpcAsyncDeps{is_query_canceled, forget_query_cancellation},
              MakeDesktopGraphHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleLiveBrowserQuery(method, params, ipc_seq, callback, MakeLiveBrowserHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleShareTemplateQuery(method, params, callback, MakeShareTemplateHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleWorkspaceQuery(
              method,
              params,
              callback,
              IpcAsyncDeps{is_query_canceled, forget_query_cancellation},
              MakeWorkspaceHandlerDeps(main_window_)))
      {
        return true;
      }

      if (HandleSnapshotQuery(
              method,
              params,
              callback,
              IpcAsyncDeps{is_query_canceled, forget_query_cancellation},
              MakeSnapshotHandlerDeps(main_window_)))
      {
        return true;
      }

      if (method == "system.requestExit")
      {
        if (main_window_)
        {
          main_window_->RequestClose();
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
        StartAsyncResponse(callback, std::move(future), is_query_canceled, forget_query_cancellation);
        return true;
      }

      if (method == "shell.pickDirectory")
      {
        const auto title = params.value("title", "Select Folder");
        std::wstring title_w = util::Utf8ToPath(title).wstring();
        BROWSEINFOW bi{};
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
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.pickDirectory",
            "shell",
            nlohmann::json{{"ok", true}, {"path", PathToUtf8(out_path)}},
            nlohmann::json{{"title", title}},
            nlohmann::json{{"entity_type", "directory"}, {"entity_id", PathToUtf8(out_path)}},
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
        ofn.hwndOwner = nullptr;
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
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "shell.pickFile",
            "shell",
            nlohmann::json{{"ok", true}, {"path", PathToUtf8(out_path)}},
            nlohmann::json{{"title", title}},
            nlohmann::json{{"entity_type", "file"}, {"entity_id", PathToUtf8(out_path)}},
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
        const auto target = util::Utf8ToPath(path);
        const auto result = ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr,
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
        const bool enabled = params.value("enabled", false);
        main_window_->risk_policy().safe_mode_override = enabled;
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
        const int max_lines = params.value("max_lines", 200);
        const auto filter = params.value("filter", "");
        const auto log_path = util::GetActionsLogPath();

        std::ifstream in(log_path, std::ios::in | std::ios::binary);
        nlohmann::json items = nlohmann::json::array();
        if (in.is_open())
        {
          std::string line;
          std::vector<std::string> lines;
          while (std::getline(in, line))
          {
            if (!filter.empty() && line.find(filter) == std::string::npos)
            {
              continue;
            }
            lines.push_back(line);
          }
          const int start = std::max(0, static_cast<int>(lines.size()) - max_lines);
          for (int i = start; i < static_cast<int>(lines.size()); i++)
          {
            try
            {
              items.push_back(util::ParseJsonOrThrow(lines[static_cast<size_t>(i)]));
            }
            catch (...)
            {
            }
          }
        }

        const auto response = BuildInfrastructureQueryEnvelopeResponse(
            "diagnostics.tailLogs",
            "diagnostics",
            nlohmann::json{{"ok", true}, {"items", items}},
            nlohmann::json{{"max_lines", max_lines},
                           {"filter", filter.empty() ? nlohmann::json(nullptr) : nlohmann::json(filter)}},
            nlohmann::json{{"entity_type", "action_log"}, {"entity_id", "global"}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }

      callback->Failure(404, ("unknown method: " + method).c_str());
      return true;
    }
    catch (const std::exception &e)
    {
      spdlog::warn("IPC parse/dispatch failed: {}", e.what());
      callback->Failure(400, e.what());
      return true;
    }
  }

  bool IpcRouter::IsQueryCanceled(int64_t query_id) const
  {
    std::scoped_lock lock(canceled_queries_mu_);
    return canceled_queries_.find(query_id) != canceled_queries_.end();
  }

  void IpcRouter::ForgetQueryCancellation(int64_t query_id)
  {
    std::scoped_lock lock(canceled_queries_mu_);
    canceled_queries_.erase(query_id);
  }

  void IpcRouter::OnQueryCanceled(CefRefPtr<CefBrowser> /*browser*/,
                                  CefRefPtr<CefFrame> /*frame*/,
                                  int64_t query_id)
  {
    std::scoped_lock lock(canceled_queries_mu_);
    canceled_queries_.insert(query_id);
  }

} // namespace aw
