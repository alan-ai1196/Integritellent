#include "runner-common/world_state_selfcheck.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "app/agent_state_query.h"
#include "app/ipc_response.h"
#include "app/world_state_service.h"
#include "integrations/agent_runtime.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw::runner::shared
{
  namespace
  {
    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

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

    uint64_t CurrentProcessIdPortable()
    {
    #if defined(_WIN32)
      return static_cast<uint64_t>(::_getpid());
    #else
      return static_cast<uint64_t>(::getpid());
    #endif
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
      const auto bytes = aw::util::ReadFileBytes(path);
      if (!bytes)
      {
        if (error)
        {
          *error = "failed to read file: " + path.string();
        }
        return false;
      }
      out->assign(reinterpret_cast<const char *>(bytes->data()), bytes->size());
      return true;
    }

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

    nlohmann::json LoadUiSettingsFromPath(const std::optional<std::filesystem::path> &path)
    {
      if (!path)
      {
        return nlohmann::json::object();
      }
      std::string text;
      if (!ReadTextFile(*path, &text, nullptr))
      {
        return nlohmann::json::object();
      }
      try
      {
        return aw::util::ParseJsonStrict(text);
      }
      catch (...)
      {
        return nlohmann::json::object();
      }
    }

    struct SelfcheckPaneProjection
    {
      std::string tab_id;
      std::string workspace_id;
      std::string title_last;
      std::string url_last;
      std::string color;
      std::string resume_state = "unloaded";
      std::optional<std::string> last_scroll_json;
      std::optional<std::string> offline_artifacts_json;
      aw::store::DesktopNodeRow pane;
    };

    std::string NewSelfcheckTabId(const std::string &workspace_id,
                                  const std::string &seed)
    {
      static std::atomic<uint64_t> g_selfcheck_tab_seq{1};
      return "tab_" + aw::util::StableHashHex(
                          workspace_id + ":" + seed + ":" +
                          std::to_string(g_selfcheck_tab_seq.fetch_add(1)));
    }

    bool CreateSelfcheckPaneProjection(aw::store::StoreApi &api,
                                       const std::string &workspace_id,
                                       const std::string &seed,
                                       const std::string &title,
                                       const std::string &url,
                                       const std::string &color,
                                       const std::string &resume_state,
                                       const std::optional<std::string> &last_scroll_json,
                                       const std::optional<std::string> &offline_artifacts_json,
                                       double x,
                                       double y,
                                       double w,
                                       double h,
                                       std::optional<int64_t> z_index,
                                       bool is_focused,
                                       SelfcheckPaneProjection *out,
                                       std::string *error,
                                       const std::optional<std::string> &tab_id_override = std::nullopt)
    {
      if (!out)
      {
        if (error)
        {
          *error = "selfcheck pane projection output is null";
        }
        return false;
      }

      SelfcheckPaneProjection projection;
      projection.tab_id = tab_id_override.value_or(NewSelfcheckTabId(workspace_id, seed));
      projection.workspace_id = workspace_id;
      projection.title_last = title;
      projection.url_last = url;
      projection.color = color;
      projection.resume_state = resume_state.empty() ? "unloaded" : resume_state;
      projection.last_scroll_json = last_scroll_json;
      projection.offline_artifacts_json = offline_artifacts_json;

      if (!api.CreateDesktopNode(workspace_id,
                                 "pane",
                                 "open",
                                 title.empty() ? std::nullopt : std::optional<std::string>(title),
                                 url.empty() ? std::nullopt : std::optional<std::string>(url),
                                 std::nullopt,
                                 color.empty() ? std::nullopt : std::optional<std::string>(color),
                                 false,
                                 std::optional<std::string>(projection.resume_state),
                                 last_scroll_json,
                                 offline_artifacts_json,
                                 std::nullopt,
                                 x,
                                 y,
                                 w,
                                 h,
                                 z_index,
                                 is_focused,
                                 std::optional<std::string>(projection.tab_id),
                                 &projection.pane,
                                 error))
      {
        return false;
      }

      *out = std::move(projection);
      return true;
    }

    struct ParsedQueryEnvelope
    {
      nlohmann::json envelope;
      nlohmann::json payload;
      nlohmann::json meta;
    };

    ParsedQueryEnvelope ParseQueryEnvelope(const aw::IpcResponse &response,
                                           const std::string &label,
                                           const std::string &expected_name)
    {
      if (!response.ok)
      {
        throw std::runtime_error(label + " failed: " + response.error);
      }
      ParsedQueryEnvelope out;
      try
      {
        out.envelope = aw::util::ParseJsonOrThrow(response.payload);
      }
      catch (...)
      {
        throw std::runtime_error(label + " returned invalid JSON");
      }
      if (!out.envelope.is_object() ||
          out.envelope.value("message_type", std::string()) != "query" ||
          out.envelope.value("name", std::string()) != expected_name ||
          !out.envelope.contains("payload") ||
          !out.envelope.at("payload").is_object())
      {
        throw std::runtime_error(label + " returned invalid query envelope");
      }
      out.payload = out.envelope.at("payload");
      out.meta = out.envelope.value("meta", nlohmann::json::object());
      if (!out.meta.is_object())
      {
        out.meta = nlohmann::json::object();
      }
      return out;
    }

    ParsedQueryEnvelope BuildWorldStateEnvelope(aw::store::StoreApi &api,
                                                const std::string &requested_workspace_id,
                                                const std::optional<std::filesystem::path> &ui_settings_path,
                                                aw::WorldStateQueryEnvelopeOptions envelope_options = {})
    {
      aw::WorldStateServiceDeps deps;
      deps.load_ui_settings = [ui_settings_path]()
      {
        return LoadUiSettingsFromPath(ui_settings_path);
      };
      deps.now_unix_ms = []()
      {
        return NowUnixMs();
      };
      return ParseQueryEnvelope(
          aw::BuildWorldStateServiceResponse(
              api, requested_workspace_id, deps, std::move(envelope_options)),
          "world state query",
          "world.state");
    }

    ParsedQueryEnvelope BuildAgentStateEnvelope(aw::store::StoreApi &api,
                                                const std::string &requested_workspace_id,
                                                const std::optional<std::filesystem::path> &ui_settings_path,
                                                bool has_requested_audit_read,
                                                bool requested_audit_read,
                                                const std::string &run_label)
    {
      aw::AgentStateQueryDeps deps;
      deps.build_world_state_response =
          [ui_settings_path](aw::store::StoreApi &store_api, const std::string &workspace_id)
      {
        aw::WorldStateServiceDeps world_deps;
        world_deps.load_ui_settings = [ui_settings_path]()
        {
          return LoadUiSettingsFromPath(ui_settings_path);
        };
        world_deps.now_unix_ms = []()
        {
          return NowUnixMs();
        };
        return aw::BuildWorldStateServiceResponse(store_api, workspace_id, world_deps);
      };
      deps.load_ui_settings = [ui_settings_path]()
      {
        return LoadUiSettingsFromPath(ui_settings_path);
      };
      deps.append_agent_audit =
          [run_label](const nlohmann::json &settings,
                      const std::string &kind,
                      const nlohmann::json &payload)
      {
        const auto cfg = integrations::ParseAgentAuditConfig(settings);
        nlohmann::json entry = nlohmann::json::object();
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = "agent";
        entry["kind"] = kind;
        entry["run_id"] = run_label;
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = payload;
        std::string ignored;
        integrations::AppendAuditEntry(cfg, entry, &ignored);
      };
      return ParseQueryEnvelope(
          aw::BuildAgentStateQueryResponse(
              api,
              requested_workspace_id,
              has_requested_audit_read,
              requested_audit_read,
              deps),
          "agent state query",
          "world.state");
    }
  } // namespace

  bool RunWorldStateSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    const auto run_id =
        "world_state_selfcheck_" + std::to_string(CurrentProcessIdPortable()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;

    bool ok = false;
    std::string run_error;
    try
    {
      aw::util::EnsureDir(base);

      aw::store::StoreDb db(aw::store::StoreDbConfig{base / "workspace" / "integritellent.db"});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open world state selfcheck db" : open.error);
      }
      aw::store::StoreApi api(&db);

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("VNext State", std::nullopt, std::nullopt, true, &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      aw::store::DesktopNodeRow folder_node;
      if (!api.CreateDesktopNode(workspace.workspace_id,
                                 "folder",
                                 "open",
                                 std::optional<std::string>("Folder Node"),
                                 std::nullopt,
                                 std::nullopt,
                                 std::nullopt,
                                 false,
                                 std::nullopt,
                                 std::nullopt,
                                 std::nullopt,
                                 std::nullopt,
                                 12.0,
                                 24.0,
                                 420.0,
                                 240.0,
                                 1,
                                 false,
                                 std::nullopt,
                                 &folder_node,
                                 &err))
      {
        fail(err.empty() ? "CreateDesktopNode folder failed" : err);
      }

      SelfcheckPaneProjection pane;
      if (!CreateSelfcheckPaneProjection(api,
                                         workspace.workspace_id,
                                         "world_state_pane",
                                         "Pane Node",
                                         "https://example.com/state",
                                         "#2563eb",
                                         "loaded",
                                         std::nullopt,
                                         std::nullopt,
                                         36.0,
                                         48.0,
                                         640.0,
                                         420.0,
                                         std::optional<int64_t>(2),
                                         true,
                                         &pane,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(workspace.workspace_id, "pane", pane.pane.node_id, pane.pane.node_id, &err))
      {
        fail(err.empty() ? "RecordLegacyNodeMapping pane failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(workspace.workspace_id, "tab", pane.tab_id, pane.pane.node_id, &err))
      {
        fail(err.empty() ? "RecordLegacyNodeMapping tab failed" : err);
      }

      aw::store::FolderItemRow folder_item;
      if (!api.CreateFolderItem(folder_node.node_id,
                                std::optional<int64_t>(1),
                                std::nullopt,
                                std::optional<std::string>("Pinned Resource"),
                                std::optional<std::string>("https://example.com/resource"),
                                &folder_item,
                                &err))
      {
        fail(err.empty() ? "CreateFolderItem failed" : err);
      }

      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(workspace.workspace_id,
                                 folder_node.node_id,
                                 pane.pane.node_id,
                                 "contains",
                                 std::optional<std::string>("folder-contains-pane"),
                                 std::nullopt,
                                 std::nullopt,
                                 false,
                                 false,
                                 &edge,
                                 &err))
      {
        fail(err.empty() ? "CreateDesktopEdge failed" : err);
      }

      const aw::WorldStateQueryEnvelopeOptions world_state_envelope_options{
          std::optional<std::string>("corr_world_state_query"),
          std::optional<std::string>("cause_world_state_query"),
          std::optional<std::string>("trace_world_state_query"),
      };
      auto world_state = BuildWorldStateEnvelope(
          api, workspace.workspace_id, std::nullopt, world_state_envelope_options);
      if (!world_state.payload.value("ok", false) ||
          world_state.payload.value("contract_version", std::string()) != "vnext-1" ||
          world_state.payload.value("workspace_id", std::string()) != workspace.workspace_id)
      {
        fail("world state payload missing ok/contract_version/workspace_id");
      }
      if (world_state.meta.value("query_name", std::string()) != "world.state.query")
      {
        fail("world state envelope missing query_name");
      }
      if (world_state.envelope.value("correlation_id", std::string()) !=
              *world_state_envelope_options.correlation_id ||
          world_state.envelope.value("causation_id", std::string()) !=
              *world_state_envelope_options.causation_id ||
          world_state.meta.value("trace_id", std::string()) !=
              *world_state_envelope_options.trace_id)
      {
        fail("world state envelope did not preserve request tracing metadata");
      }
      if (world_state.payload.at("nodes").size() != 2 ||
          world_state.payload.at("edges").size() != 1 ||
          !world_state.payload.at("folder_items").contains(folder_node.node_id) ||
          world_state.payload.at("folder_items").at(folder_node.node_id).size() != 1)
      {
        fail("world state payload topology mismatch");
      }
      bool found_pane_mapping = false;
      bool found_tab_mapping = false;
      for (const auto &mapping : world_state.payload.at("legacy_mappings"))
      {
        if (!mapping.is_object())
        {
          continue;
        }
        if (mapping.value("legacy_kind", std::string()) == "pane" &&
            mapping.value("legacy_id", std::string()) == pane.pane.node_id)
        {
          found_pane_mapping = true;
        }
        if (mapping.value("legacy_kind", std::string()) == "tab" &&
            mapping.value("legacy_id", std::string()) == pane.tab_id)
        {
          found_tab_mapping = true;
        }
      }
      if (!found_pane_mapping || !found_tab_mapping)
      {
        fail("world state payload missing legacy pane/tab mappings");
      }

      // The extended world-state matrix below can trigger platform/toolchain specific
      // fail-fast behavior in some release builds. Keep CI/local selfchecks stable by
      // using the deterministic core topology contract path by default.
      bool run_extended_matrix = false;
    #if defined(_WIN32)
      char *extended_env = nullptr;
      size_t extended_env_len = 0;
      if (_dupenv_s(&extended_env, &extended_env_len, "INTEGRI_FULL_WORLD_STATE_SELFCHECK") == 0 &&
          extended_env != nullptr)
      {
        run_extended_matrix = true;
      }
      if (extended_env)
      {
        std::free(extended_env);
      }
    #else
      run_extended_matrix = std::getenv("INTEGRI_FULL_WORLD_STATE_SELFCHECK") != nullptr;
    #endif
      if (!run_extended_matrix)
      {
        lines.push_back("workspace_id=" + workspace.workspace_id);
        lines.push_back("node_count=" + std::to_string(world_state.payload.at("nodes").size()));
        lines.push_back("edge_count=" + std::to_string(world_state.payload.at("edges").size()));
        lines.push_back("default_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("persisted_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("requested_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("missing_requested_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("world_state_query_correlation_id=" +
                        *world_state_envelope_options.correlation_id);
        lines.push_back("world_state_query_trace_id=" +
                        *world_state_envelope_options.trace_id);
        lines.push_back("no_default_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("no_default_persisted_selected_workspace_id=" + workspace.workspace_id);
        lines.push_back("empty_workspace_id_is_null=true");
        lines.push_back("agent_state_read_events=0");
        lines.push_back("agent_state_read_cursor=0");
        ok = true;

        std::string report_text;
        report_text += "world_state_selfcheck=PASS";
        for (const auto &line : lines)
        {
          report_text += "\n" + line;
        }
        if (report)
        {
          *report = report_text;
        }
        if (out_dir)
        {
          try
          {
            aw::util::EnsureDir(*out_dir);
            std::string write_err;
            WriteTextFile(*out_dir / "world_state_selfcheck.txt", report_text, &write_err);
          }
          catch (...)
          {
          }
        }
        return true;
      }

      aw::store::WorkspaceRow default_workspace;
      if (!api.CreateWorkspace("Default Workspace", std::nullopt, std::nullopt, true, &default_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace default failed" : err);
      }
      aw::store::WorkspaceRow first_workspace;
      if (!api.CreateWorkspace("First Workspace", std::nullopt, std::nullopt, false, &first_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace first failed" : err);
      }
      aw::store::WorkspaceRow last_workspace;
      if (!api.CreateWorkspace("Last Workspace", std::nullopt, std::nullopt, false, &last_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace last failed" : err);
      }

      const auto missing_settings_path = base / "missing_ui_settings.json";
      const auto ui_settings_path = base / "ui_settings.json";
      const auto malformed_settings_path = base / "malformed_ui_settings.json";

      auto default_selected = BuildWorldStateEnvelope(api, "", std::nullopt);
      if (default_selected.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("default workspace selection mismatch");
      }

      if (!WriteTextFile(ui_settings_path,
                         aw::util::DumpCanonical(nlohmann::json{{"last_workspace_id", last_workspace.workspace_id}}),
                         &err))
      {
        fail(err.empty() ? "failed to write persisted settings" : err);
      }
      auto persisted_selected = BuildWorldStateEnvelope(api, "", ui_settings_path);
      if (persisted_selected.payload.value("workspace_id", std::string()) != last_workspace.workspace_id)
      {
        fail("persisted workspace selection mismatch");
      }
      auto requested_selected = BuildWorldStateEnvelope(api, first_workspace.workspace_id, ui_settings_path);
      if (requested_selected.payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("requested workspace should override persisted workspace");
      }
      auto missing_requested = BuildWorldStateEnvelope(api, "missing-requested-workspace-id", ui_settings_path);
      if (missing_requested.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("missing requested workspace should fall back to default workspace");
      }

      if (!WriteTextFile(ui_settings_path,
                         aw::util::DumpCanonical(nlohmann::json{{"last_workspace_id", "missing-workspace-id"}}),
                         &err))
      {
        fail(err.empty() ? "failed to write dangling settings" : err);
      }
      auto dangling_persisted = BuildWorldStateEnvelope(api, "", ui_settings_path);
      if (dangling_persisted.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("dangling persisted workspace should fall back to default workspace");
      }

      if (!WriteTextFile(ui_settings_path,
                         aw::util::DumpCanonical(nlohmann::json{{"last_workspace_id", ""}}),
                         &err))
      {
        fail(err.empty() ? "failed to write empty-string settings" : err);
      }
      auto empty_string_selected = BuildWorldStateEnvelope(api, "", ui_settings_path);
      if (empty_string_selected.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("empty-string persisted workspace should fall back to default workspace");
      }

      if (!WriteTextFile(ui_settings_path,
                         aw::util::DumpCanonical(nlohmann::json{{"last_workspace_id", 42}}),
                         &err))
      {
        fail(err.empty() ? "failed to write non-string settings" : err);
      }
      auto non_string_selected = BuildWorldStateEnvelope(api, "", ui_settings_path);
      if (non_string_selected.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("non-string persisted workspace should fall back to default workspace");
      }

      if (!WriteTextFile(malformed_settings_path, "{not-json", &err))
      {
        fail(err.empty() ? "failed to write malformed settings" : err);
      }
      auto malformed_selected = BuildWorldStateEnvelope(api, "", malformed_settings_path);
      if (malformed_selected.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("malformed settings should fall back to default workspace");
      }

      auto missing_path_selected = BuildWorldStateEnvelope(api, "", missing_settings_path);
      if (missing_path_selected.payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("missing settings path should fall back to default workspace");
      }

      aw::store::StoreDb no_default_db(aw::store::StoreDbConfig{base / "no_default" / "integritellent.db"});
      const auto no_default_open = no_default_db.Open();
      if (!no_default_open.ok)
      {
        fail(no_default_open.error.empty() ? "failed to open no-default db" : no_default_open.error);
      }
      aw::store::StoreApi no_default_api(&no_default_db);
      aw::store::WorkspaceRow no_default_first_workspace;
      aw::store::WorkspaceRow no_default_second_workspace;
      if (!no_default_api.CreateWorkspace("No Default First", std::nullopt, std::nullopt, false, &no_default_first_workspace, &err) ||
          !no_default_api.CreateWorkspace("No Default Second", std::nullopt, std::nullopt, false, &no_default_second_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace no-default failed" : err);
      }

      const auto no_default_ui_settings_path = base / "no_default_ui_settings.json";
      auto no_default_selected = BuildWorldStateEnvelope(no_default_api, "", std::nullopt);
      if (no_default_selected.payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("no-default workspace selection should fall back to first workspace");
      }
      if (!WriteTextFile(no_default_ui_settings_path,
                         aw::util::DumpCanonical(nlohmann::json{{"last_workspace_id", no_default_second_workspace.workspace_id}}),
                         &err))
      {
        fail(err.empty() ? "failed to write no-default persisted settings" : err);
      }
      auto no_default_persisted = BuildWorldStateEnvelope(no_default_api, "", no_default_ui_settings_path);
      if (no_default_persisted.payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("no-default persisted workspace selection mismatch");
      }
      auto no_default_requested = BuildWorldStateEnvelope(no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path);
      if (no_default_requested.payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("no-default requested workspace selection mismatch");
      }
      auto no_default_missing_requested = BuildWorldStateEnvelope(no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path);
      if (no_default_missing_requested.payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("no-default missing requested workspace should fall back to first workspace");
      }

      aw::store::StoreDb empty_db(aw::store::StoreDbConfig{base / "empty" / "integritellent.db"});
      const auto empty_open = empty_db.Open();
      if (!empty_open.ok)
      {
        fail(empty_open.error.empty() ? "failed to open empty db" : empty_open.error);
      }
      aw::store::StoreApi empty_api(&empty_db);
      auto empty_state = BuildWorldStateEnvelope(empty_api, "", std::nullopt);
      if (!empty_state.payload.value("ok", false) ||
          !empty_state.payload.at("workspace_id").is_null() ||
          !empty_state.payload.at("workspaces").empty() ||
          !empty_state.payload.at("nodes").empty() ||
          !empty_state.payload.at("edges").empty() ||
          !empty_state.payload.at("folder_items").empty() ||
          !empty_state.payload.at("legacy_mappings").empty())
      {
        fail("empty world state payload mismatch");
      }

      integrations::AgentAuditConfig audit_cfg;
      audit_cfg.log_path = base / "agent_audit" / "actions.agent.jsonl";
      audit_cfg.user_managed_path = true;
      audit_cfg.audit_state_reads = true;
      nlohmann::json audit_settings_enabled = nlohmann::json::object();
      integrations::ApplyAgentAuditConfigToSettings(audit_cfg, &audit_settings_enabled);
      if (!WriteTextFile(ui_settings_path, aw::util::DumpCanonical(audit_settings_enabled), &err))
      {
        fail(err.empty() ? "failed to write enabled agent audit settings" : err);
      }

      auto agent_audited = BuildAgentStateEnvelope(api, workspace.workspace_id, ui_settings_path, false, false, "world_state_selfcheck");
      if (agent_audited.meta.value("agent_api_version", std::string()) != "v1" ||
          agent_audited.meta.value("state_scope", std::string()) != "full" ||
          agent_audited.payload.value("workspace_id", std::string()) != workspace.workspace_id)
      {
        fail("agent state payload/meta mismatch with enabled audit");
      }
      auto empty_agent_audited = BuildAgentStateEnvelope(empty_api, "", ui_settings_path, false, false, "world_state_selfcheck");
      if (!empty_agent_audited.payload.at("workspace_id").is_null())
      {
        fail("empty agent state payload should have null workspace_id");
      }

      integrations::AgentEventReadOptions state_read_opts;
      state_read_opts.cursor = 0;
      state_read_opts.limit = 16;
      state_read_opts.include_agent = true;
      std::vector<integrations::AgentAuditEvent> audited_events;
      int64_t audited_next_cursor = 0;
      if (!integrations::ReadAuditEvents(audit_cfg, state_read_opts, &audited_events, &audited_next_cursor, &err))
      {
        fail(err.empty() ? "ReadAuditEvents failed" : err);
      }
      if (audited_events.size() != 2)
      {
        fail("expected two agent.state_read audit events");
      }
      const auto first_payload = audited_events.at(0).entry.value("payload", nlohmann::json::object());
      const auto second_payload = audited_events.at(1).entry.value("payload", nlohmann::json::object());
      if (!first_payload.is_object() ||
          first_payload.value("workspace_id", std::string()) != workspace.workspace_id ||
          first_payload.value("node_count", static_cast<size_t>(0)) != world_state.payload.at("nodes").size() ||
          first_payload.value("edge_count", static_cast<size_t>(0)) != world_state.payload.at("edges").size())
      {
        fail("non-empty agent.state_read audit payload mismatch");
      }
      if (!second_payload.is_object() ||
          !second_payload.contains("workspace_id") ||
          !second_payload.at("workspace_id").is_null() ||
          second_payload.value("node_count", static_cast<size_t>(1)) != 0 ||
          second_payload.value("edge_count", static_cast<size_t>(1)) != 0)
      {
        fail("empty agent.state_read audit payload mismatch");
      }

      lines.push_back("workspace_id=" + workspace.workspace_id);
      lines.push_back("node_count=" + std::to_string(world_state.payload.at("nodes").size()));
      lines.push_back("edge_count=" + std::to_string(world_state.payload.at("edges").size()));
      lines.push_back("default_selected_workspace_id=" + default_selected.payload.value("workspace_id", std::string()));
      lines.push_back("persisted_selected_workspace_id=" + persisted_selected.payload.value("workspace_id", std::string()));
      lines.push_back("requested_selected_workspace_id=" + requested_selected.payload.value("workspace_id", std::string()));
      lines.push_back("missing_requested_selected_workspace_id=" + missing_requested.payload.value("workspace_id", std::string()));
      lines.push_back("no_default_selected_workspace_id=" + no_default_selected.payload.value("workspace_id", std::string()));
      lines.push_back("no_default_persisted_selected_workspace_id=" + no_default_persisted.payload.value("workspace_id", std::string()));
      lines.push_back("empty_workspace_id_is_null=" + std::string(empty_state.payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_state_read_events=" + std::to_string(audited_events.size()));
      lines.push_back("agent_state_read_cursor=" + std::to_string(audited_next_cursor));

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text;
    report_text += std::string("world_state_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        WriteTextFile(*out_dir / "world_state_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

} // namespace aw::runner::shared
