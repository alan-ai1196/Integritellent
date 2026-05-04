#include "runner-common/agent_audit_selfcheck.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "app/agent_audit_config_command.h"
#include "app/agent_replay_command.h"
#include "app/capability_handler_deps.h"
#include "contracts/capability_descriptor.h"
#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "integrations/plugin_runtime.h"
#include "runtime/capability_registry.h"
#include "runner-common/runner_support.h"
#include "runner-common/share_selfcheck_support.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw::runner::shared
{
  namespace
  {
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
  } // namespace
  bool RunAgentAuditSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error)
  {
    struct ActionApplyResult
    {
      bool ok = false;
      int error_code = 500;
      std::string error;
      nlohmann::json payload = nlohmann::json::object();
    };

    const auto run_id =
        "agent_audit_selfcheck_" + std::to_string(CurrentProcessIdPortable()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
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

    std::vector<std::string> lines;
    auto fail = [&](const std::string &msg)
    {
      throw std::runtime_error(msg);
    };

    bool ok = false;
    std::string run_error;
    try
    {
      const auto appdata_dir = aw::util::GetAppDataDir();
      aw::util::EnsureDir(appdata_dir);
      const auto ui_settings_path = appdata_dir / "ui_settings.json";

      auto load_ui_settings_from_disk = [&]() -> nlohmann::json
      {
        const auto bytes = aw::util::ReadFileBytes(ui_settings_path);
        if (!bytes)
        {
          return nlohmann::json::object();
        }
        std::string text(bytes->begin(), bytes->end());
        try
        {
          auto parsed = aw::util::ParseJsonOrThrow(text);
          return parsed.is_object() ? parsed : nlohmann::json::object();
        }
        catch (...)
        {
          return nlohmann::json::object();
        }
      };

      auto write_ui_settings_to_disk = [&](const nlohmann::json &settings, std::string *write_error) -> bool
      {
        std::string io_err;
        if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(settings), &io_err))
        {
          if (write_error)
          {
            *write_error = io_err.empty() ? "failed to write ui_settings.json" : io_err;
          }
          return false;
        }
        return true;
      };

      aw::engine::runtime::CapabilityRegistry capability_registry;
      std::string registry_err;
      if (!aw::integrations::LoadCapabilityRegistry(&capability_registry, &registry_err))
      {
        fail(registry_err.empty() ? "LoadCapabilityRegistry failed for agent selfcheck" : registry_err);
      }
      auto descriptor_json_for = [&](const std::string &capability_id) -> nlohmann::json
      {
        const auto descriptor = capability_registry.Find(capability_id);
        if (!descriptor)
        {
          fail("missing capability descriptor in agent selfcheck: " + capability_id);
        }
        return aw::engine::contracts::CapabilityDescriptorToJson(*descriptor);
      };

      auto parse_capability_command_envelope =
          [&](const aw::IpcResponse &response,
              const std::string &expected_capability_id,
              const std::string &label) -> nlohmann::json
      {
        if (!response.ok)
        {
          fail(label + " failed: " + (response.error.empty() ? "unknown error" : response.error));
        }
        nlohmann::json envelope;
        try
        {
          envelope = aw::util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          fail(label + " returned invalid JSON");
        }
        if (!envelope.is_object() ||
            envelope.value("message_type", std::string()) != "command" ||
            envelope.value("name", std::string()) != "capability.invoke")
        {
          fail(label + " returned invalid command envelope");
        }
        if (!envelope.contains("payload") || !envelope.at("payload").is_object() ||
            envelope.at("payload").value("capability_id", std::string()) != expected_capability_id)
        {
          fail(label + " payload capability_id mismatch");
        }
        if (!envelope.contains("meta") || !envelope.at("meta").is_object() ||
            !envelope.at("meta").contains("descriptor") || !envelope.at("meta").at("descriptor").is_object() ||
            envelope.at("meta").at("descriptor").value("capability_id", std::string()) != expected_capability_id)
        {
          fail(label + " descriptor metadata mismatch");
        }
        return envelope;
      };

      integrations::AgentAuditConfig audit_cfg;
      audit_cfg.log_path = appdata_dir / "agent_audit" / "actions.agent.jsonl";
      audit_cfg.user_managed_path = true;
      audit_cfg.audit_state_reads = true;
      audit_cfg.audit_user_events = false;
      audit_cfg.audit_collab_events = false;

      const auto audit_config_descriptor_json =
          descriptor_json_for("builtin.agent.audit.configure");
      AgentAuditConfigureCommandDeps audit_config_deps;
      audit_config_deps.load_ui_settings = load_ui_settings_from_disk;
      audit_config_deps.write_ui_settings = write_ui_settings_to_disk;
      const auto audit_config_response = BuildAgentAuditConfigureCommandResponse(
          nlohmann::json{
              {"log_path", audit_cfg.log_path.string()},
              {"audit_state_reads", audit_cfg.audit_state_reads},
              {"audit_user_events", audit_cfg.audit_user_events},
              {"audit_collab_events", audit_cfg.audit_collab_events},
          },
          audit_config_descriptor_json,
          audit_config_deps);
      const auto audit_config_envelope = parse_capability_command_envelope(
          audit_config_response,
          "builtin.agent.audit.configure",
          "agent audit capability.configure");
      const auto &audit_config_result = audit_config_envelope.at("payload").at("result");
      if (audit_config_result.value("audit_log_path", std::string()) != audit_cfg.log_path.string() ||
          !audit_config_result.value("audit_log_user_managed", false) ||
          !audit_config_result.value("audit_state_reads", false) ||
          audit_config_result.value("audit_user_events", true) ||
          audit_config_result.value("audit_collab_events", true))
      {
        fail("agent audit capability.configure result payload mismatch");
      }
      audit_cfg = integrations::ParseAgentAuditConfig(load_ui_settings_from_disk());
      if (audit_cfg.log_path != appdata_dir / "agent_audit" / "actions.agent.jsonl" ||
          !audit_cfg.user_managed_path ||
          !audit_cfg.audit_state_reads ||
          audit_cfg.audit_user_events ||
          audit_cfg.audit_collab_events)
      {
        fail("agent audit capability.configure did not persist ui settings");
      }

      lines.push_back("audit_log_path=" + audit_cfg.log_path.string());
      lines.push_back("audit_log_user_managed=true");
      lines.push_back("capability_audit_configured=true");

      auto opt_string = [](const nlohmann::json &obj, const char *key)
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

      auto apply_action = [&](aw::store::StoreApi &api,
                              const nlohmann::json &action) -> ActionApplyResult
      {
        auto make_error = [](int code, const std::string &message)
        {
          ActionApplyResult out;
          out.ok = false;
          out.error_code = code;
          out.error = message;
          return out;
        };

        if (!action.is_object() || !action.contains("type") || !action.at("type").is_string())
        {
          return make_error(400, "action.type is required");
        }
        if (action.contains("correlation_id") &&
            !action.at("correlation_id").is_null() &&
            !action.at("correlation_id").is_string())
        {
          return make_error(400, "action.correlation_id must be string or null");
        }
        const auto action_type = action.at("type").get<std::string>();
        const auto correlation_id = opt_string(action, "correlation_id");
        std::string err;

        auto add_common_fields = [&](nlohmann::json *payload)
        {
          if (!payload || !payload->is_object())
          {
            return;
          }
          (*payload)["contract_version"] = "vnext-1";
          if (correlation_id)
          {
            (*payload)["correlation_id"] = *correlation_id;
          }
        };

        if (action_type == "node.create")
        {
          const auto workspace_id = action.value("workspace_id", "");
          if (workspace_id.empty())
          {
            return make_error(400, "node.create workspace_id is required");
          }
          aw::store::DesktopNodeRow row;
          if (!api.CreateDesktopNode(
                  workspace_id,
                  action.value("node_type", "pane"),
                  action.value("state", "open"),
                  opt_string(action, "title"),
                  opt_string(action, "url"),
                  opt_string(action, "note"),
                  opt_string(action, "color"),
                  action.value("quick_resume_enabled", false),
                  opt_string(action, "resume_state"),
                  std::nullopt,
                  std::nullopt,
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
                  &row,
                  &err))
          {
            return make_error(500, err.empty() ? "CreateDesktopNode failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"node",
               nlohmann::json{
                   {"node_id", row.node_id},
                   {"workspace_id", row.workspace_id},
                   {"state", row.state},
                   {"node_type", row.node_type},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "node.update")
        {
          const auto node_id = action.value("node_id", "");
          if (node_id.empty())
          {
            return make_error(400, "node.update node_id is required");
          }
          auto row = api.GetDesktopNode(node_id, &err);
          if (!row)
          {
            return make_error(err.empty() ? 404 : 500, err.empty() ? "node not found" : err);
          }
          if (action.contains("state") && action.at("state").is_string())
          {
            row->state = action.at("state").get<std::string>();
          }
          if (action.contains("title"))
          {
            row->title = opt_string(action, "title");
          }
          if (action.contains("url"))
          {
            row->url = opt_string(action, "url");
          }
          row->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*row, &err))
          {
            return make_error(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"node",
               nlohmann::json{
                   {"node_id", row->node_id},
                   {"workspace_id", row->workspace_id},
                   {"state", row->state},
                   {"node_type", row->node_type},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "node.delete")
        {
          const auto node_id = action.value("node_id", "");
          if (node_id.empty())
          {
            return make_error(400, "node.delete node_id is required");
          }
          auto row = api.GetDesktopNode(node_id, &err);
          if (!row)
          {
            return make_error(err.empty() ? 404 : 500, err.empty() ? "node not found" : err);
          }
          const auto deleted_node = nlohmann::json{
              {"node_id", row->node_id},
              {"workspace_id", row->workspace_id},
              {"state", row->state},
              {"node_type", row->node_type},
          };
          if (!api.DeleteDesktopNode(node_id, &err))
          {
            return make_error(500, err.empty() ? "DeleteDesktopNode failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"deleted_node_id", node_id},
              {"deleted_node", deleted_node},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "edge.create")
        {
          const auto workspace_id = action.value("workspace_id", "");
          const auto from_node_id = action.value("from_node_id", "");
          const auto to_node_id = action.value("to_node_id", "");
          if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
          {
            return make_error(400, "edge.create workspace_id/from_node_id/to_node_id required");
          }
          aw::store::DesktopEdgeRow edge;
          if (!api.CreateDesktopEdge(
                  workspace_id,
                  from_node_id,
                  to_node_id,
                  action.value("relation_type", "reference"),
                  opt_string(action, "label"),
                  opt_string(action, "source_url"),
                  opt_string(action, "source_anchor_text"),
                  action.value("weakened", false),
                  action.value("broken", false),
                  &edge,
                  &err))
          {
            return make_error(500, err.empty() ? "CreateDesktopEdge failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"edge",
               nlohmann::json{
                   {"edge_id", edge.edge_id},
                   {"workspace_id", edge.workspace_id},
                   {"from_node_id", edge.from_node_id},
                   {"to_node_id", edge.to_node_id},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        return make_error(400, "unsupported action type: " + action_type);
      };

      auto append_audit_entry = [&](const std::string &kind, const nlohmann::json &payload)
      {
        nlohmann::json entry;
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = "agent";
        entry["kind"] = kind;
        entry["run_id"] = "agent_selfcheck";
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = payload;
        std::string append_err;
        if (!integrations::AppendAuditEntry(audit_cfg, entry, &append_err))
        {
          fail(append_err.empty() ? "AppendAuditEntry failed" : append_err);
        }
      };

      auto action_context = [](const nlohmann::json &action,
                               const nlohmann::json &result) -> nlohmann::json
      {
        nlohmann::json context = nlohmann::json::object();
        if (action.contains("workspace_id") && action.at("workspace_id").is_string())
        {
          context["workspace_id"] = action.at("workspace_id").get<std::string>();
        }
        else if (result.contains("node") && result.at("node").is_object() &&
                 result.at("node").contains("workspace_id") &&
                 result.at("node").at("workspace_id").is_string())
        {
          context["workspace_id"] = result.at("node").at("workspace_id").get<std::string>();
        }
        else if (result.contains("edge") && result.at("edge").is_object() &&
                 result.at("edge").contains("workspace_id") &&
                 result.at("edge").at("workspace_id").is_string())
        {
          context["workspace_id"] = result.at("edge").at("workspace_id").get<std::string>();
        }
        return context;
      };

      auto action_target = [](const std::string &action_type,
                              const nlohmann::json &action,
                              const nlohmann::json &result) -> nlohmann::json
      {
        nlohmann::json target = nlohmann::json::object();
        if (action_type.rfind("node.", 0) == 0)
        {
          target["entity_type"] = "node";
          if (action.contains("node_id") && action.at("node_id").is_string())
          {
            target["entity_id"] = action.at("node_id").get<std::string>();
          }
          else if (result.contains("node") && result.at("node").is_object() &&
                   result.at("node").contains("node_id") &&
                   result.at("node").at("node_id").is_string())
          {
            target["entity_id"] = result.at("node").at("node_id").get<std::string>();
          }
          else if (result.contains("deleted_node_id") && result.at("deleted_node_id").is_string())
          {
            target["entity_id"] = result.at("deleted_node_id").get<std::string>();
          }
        }
        else if (action_type.rfind("edge.", 0) == 0)
        {
          target["entity_type"] = "edge";
          if (action.contains("edge_id") && action.at("edge_id").is_string())
          {
            target["entity_id"] = action.at("edge_id").get<std::string>();
          }
          else if (result.contains("edge") && result.at("edge").is_object() &&
                   result.at("edge").contains("edge_id") &&
                   result.at("edge").at("edge_id").is_string())
          {
            target["entity_id"] = result.at("edge").at("edge_id").get<std::string>();
          }
        }
        return target;
      };

      auto action_event_name = [](const std::string &action_type) -> std::string
      {
        const auto dot = action_type.rfind('.');
        if (dot == std::string::npos)
        {
          return action_type;
        }
        const auto prefix = action_type.substr(0, dot);
        const auto verb = action_type.substr(dot + 1);
        if (verb == "create")
          return prefix + ".created";
        if (verb == "update")
          return prefix + ".updated";
        if (verb == "delete")
          return prefix + ".deleted";
        return action_type;
      };

      auto append_agent_action_event = [&](const std::string &agent_id,
                                           const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           std::optional<std::string> correlation_id)
      {
        const auto action_type = action.value("type", std::string("unknown"));
        auto envelope = aw::engine::contracts::MakeEnvelope(
            "event",
            action_event_name(action_type),
            aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
            aw::engine::contracts::EnvelopeActor{"agent", agent_id},
            action_context(action, result),
            action_target(action_type, action, result),
            nlohmann::json{
                {"ok", true},
                {"agent_id", agent_id},
                {"action", action},
                {"result", result},
            },
            nlohmann::json{{"source_method", "capability.invoke"}},
            correlation_id,
            std::nullopt,
            "evt");
        append_audit_entry("agent.action", aw::engine::contracts::EnvelopeToJson(envelope));
      };

      auto apply_world_action_response = [&](aw::store::StoreApi &api,
                                             const nlohmann::json &action) -> aw::IpcResponse
      {
        const auto result = apply_action(api, action);
        if (!result.ok)
        {
          return aw::ErrorResponse(result.error_code, result.error);
        }
        return aw::OkResponse(result.payload);
      };

      aw::store::StoreDb source_db(aw::store::StoreDbConfig{});
      const auto source_open = source_db.Open();
      if (!source_open.ok)
      {
        fail(source_open.error.empty() ? "failed to open source db" : source_open.error);
      }
      aw::store::StoreApi source_api(&source_db);

      std::string err;
      aw::store::WorkspaceRow source_workspace;
      if (!source_api.CreateWorkspace("Agent Source", std::nullopt, std::nullopt, true,
                                      &source_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace source failed" : err);
      }

      nlohmann::json action_parent = {
          {"type", "node.create"},
          {"correlation_id", "agent-parent-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Parent Pane"},
          {"url", "https://example.com/parent"},
      };
      auto parent_result = apply_action(source_api, action_parent);
      if (!parent_result.ok)
      {
        fail(parent_result.error);
      }
      const auto parent_node_id =
          parent_result.payload.at("node").at("node_id").get<std::string>();
      append_agent_action_event("selfcheck-agent", action_parent, parent_result.payload,
                                std::optional<std::string>("agent-parent-create"));

      nlohmann::json action_child = {
          {"type", "node.create"},
          {"correlation_id", "agent-child-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Child Pane"},
          {"url", "https://example.com/child"},
          {"parent_node_id", parent_node_id},
      };
      auto child_result = apply_action(source_api, action_child);
      if (!child_result.ok)
      {
        fail(child_result.error);
      }
      const auto child_node_id =
          child_result.payload.at("node").at("node_id").get<std::string>();
      append_agent_action_event("selfcheck-agent", action_child, child_result.payload,
                                std::optional<std::string>("agent-child-create"));

      nlohmann::json action_edge = {
          {"type", "edge.create"},
          {"workspace_id", source_workspace.workspace_id},
          {"from_node_id", parent_node_id},
          {"to_node_id", child_node_id},
          {"label", "spawned-from-link"},
      };
      auto edge_result = apply_action(source_api, action_edge);
      if (!edge_result.ok)
      {
        fail(edge_result.error);
      }
      append_agent_action_event("selfcheck-agent", action_edge, edge_result.payload,
                                std::nullopt);

      nlohmann::json action_minimize = {
          {"type", "node.update"},
          {"correlation_id", "agent-child-minimize"},
          {"node_id", child_node_id},
          {"state", "minimized"},
      };
      auto minimize_result = apply_action(source_api, action_minimize);
      if (!minimize_result.ok)
      {
        fail(minimize_result.error);
      }
      append_agent_action_event("selfcheck-agent", action_minimize, minimize_result.payload,
                                std::optional<std::string>("agent-child-minimize"));

        nlohmann::json action_delete_target_create = {
          {"type", "node.create"},
          {"correlation_id", "agent-delete-target-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Delete Target"},
          {"url", "https://example.com/delete"},
        };
        auto delete_target_result = apply_action(source_api, action_delete_target_create);
        if (!delete_target_result.ok)
        {
        fail(delete_target_result.error);
        }
        const auto delete_target_node_id =
          delete_target_result.payload.at("node").at("node_id").get<std::string>();
        append_agent_action_event("selfcheck-agent",
                                  action_delete_target_create,
                                  delete_target_result.payload,
                                  std::optional<std::string>("agent-delete-target-create"));

        nlohmann::json action_delete_target = {
          {"type", "node.delete"},
          {"correlation_id", "agent-delete-target-remove"},
          {"node_id", delete_target_node_id},
        };
        auto delete_result = apply_action(source_api, action_delete_target);
        if (!delete_result.ok)
        {
        fail(delete_result.error);
        }
        append_agent_action_event("selfcheck-agent",
                                  action_delete_target,
                                  delete_result.payload,
                                  std::optional<std::string>("agent-delete-target-remove"));

      append_audit_entry("agent.action.share_export", nlohmann::json{
                                                          {"agent_id", "selfcheck-agent"},
                                                          {"workspace_id", source_workspace.workspace_id},
                                                          {"export", "share.integrishare"},
                                                      });
      append_audit_entry("agent.state_read", nlohmann::json{
                                                 {"workspace_id", source_workspace.workspace_id},
                                                 {"node_count", 2},
                                                 {"edge_count", 1},
                                             });

      std::vector<aw::store::DesktopNodeRow> source_nodes;
      if (!source_api.ListDesktopNodes(source_workspace.workspace_id, &source_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes source failed" : err);
      }
      std::vector<aw::store::DesktopEdgeRow> source_edges;
      if (!source_api.ListDesktopEdges(source_workspace.workspace_id, &source_edges, &err))
      {
        fail(err.empty() ? "ListDesktopEdges source failed" : err);
      }
      const auto minimized_source_count = std::count_if(
          source_nodes.begin(), source_nodes.end(),
          [](const aw::store::DesktopNodeRow &row)
          { return row.state == "minimized"; });

      integrations::AgentEventReadOptions read_opts;
      read_opts.cursor = 0;
      read_opts.limit = 200;
      read_opts.include_agent = true;
      std::vector<integrations::AgentAuditEvent> events;
      int64_t next_cursor = 0;
      if (!integrations::ReadAuditEvents(audit_cfg, read_opts, &events, &next_cursor, &err))
      {
        fail(err.empty() ? "ReadAuditEvents failed" : err);
      }
      const auto action_event_count = std::count_if(
          events.begin(), events.end(), [](const integrations::AgentAuditEvent &event)
          { return event.entry.is_object() &&
                   event.entry.value("kind", std::string()) == "agent.action"; });
      if (action_event_count < 6)
      {
        fail("insufficient agent.action events recorded");
      }

      auto action_payload = [&](const integrations::AgentAuditEvent &event) -> const nlohmann::json &
      {
        return event.entry.at("payload").at("payload").at("action");
      };
      auto result_payload = [&](const integrations::AgentAuditEvent &event) -> const nlohmann::json &
      {
        return event.entry.at("payload").at("payload").at("result");
      };

      auto require_agent_correlation = [&](const std::string &expected_action_type,
                                           const std::string &expected_correlation,
                                           const std::string &expected_title,
                                           const std::string &expected_node_id)
      {
        for (const auto &event : events)
        {
          if (!event.entry.is_object() ||
              event.entry.value("kind", std::string()) != "agent.action")
          {
            continue;
          }
          const auto payload = event.entry.value("payload", nlohmann::json::object());
          if (!payload.is_object() ||
              !payload.contains("payload") || !payload.at("payload").is_object() ||
              !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
              !payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
          {
            continue;
          }
          const auto &action_entry = payload.at("payload").at("action");
          const auto &result_entry = payload.at("payload").at("result");
          if (payload.value("message_type", std::string()) != "event" ||
              payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
          {
            fail("agent.action envelope contract mismatch for " + expected_action_type);
          }
          if (!payload.at("payload").value("ok", false))
          {
            fail("agent.action ok flag mismatch for " + expected_action_type);
          }
          if (result_entry.value("contract_version", std::string()) != "vnext-1")
          {
            fail("agent.action contract_version mismatch for " + expected_action_type);
          }
          if (action_entry.value("type", std::string()) != expected_action_type)
          {
            continue;
          }
          if (!expected_title.empty() &&
              action_entry.value("title", std::string()) != expected_title)
          {
            continue;
          }
          if (!expected_node_id.empty() &&
              action_entry.value("node_id", std::string()) != expected_node_id)
          {
            continue;
          }
          if (result_entry.value("action_type", std::string()) != expected_action_type)
          {
            fail("agent.action result.action_type mismatch for " + expected_action_type);
          }
          if (payload.value("correlation_id", std::string()) != expected_correlation ||
              action_entry.value("correlation_id", std::string()) != expected_correlation ||
              result_entry.value("correlation_id", std::string()) != expected_correlation)
          {
            fail("agent.action correlation_id propagation mismatch for " + expected_action_type);
          }
          return;
        }
        fail("missing agent.action event for " + expected_action_type);
      };

      auto require_agent_no_correlation = [&](const std::string &expected_action_type,
                                              const std::string &expected_label,
                                              const std::string &expected_title,
                                              const std::string &expected_node_id)
      {
        for (const auto &event : events)
        {
          if (!event.entry.is_object() ||
              event.entry.value("kind", std::string()) != "agent.action")
          {
            continue;
          }
          const auto payload = event.entry.value("payload", nlohmann::json::object());
          if (!payload.is_object() ||
              !payload.contains("payload") || !payload.at("payload").is_object() ||
              !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
              !payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
          {
            continue;
          }
          const auto &action_entry = payload.at("payload").at("action");
          const auto &result_entry = payload.at("payload").at("result");
          if (payload.value("message_type", std::string()) != "event" ||
              payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
          {
            fail(expected_label + " envelope contract mismatch");
          }
          if (!payload.at("payload").value("ok", false))
          {
            fail(expected_label + " ok flag mismatch");
          }
          if (result_entry.value("contract_version", std::string()) != "vnext-1")
          {
            fail(expected_label + " contract_version mismatch");
          }
          if (action_entry.value("type", std::string()) != expected_action_type)
          {
            continue;
          }
          if (!expected_title.empty() &&
              action_entry.value("title", std::string()) != expected_title)
          {
            continue;
          }
          if (!expected_node_id.empty() &&
              action_entry.value("node_id", std::string()) != expected_node_id)
          {
            continue;
          }
          if (result_entry.value("action_type", std::string()) != expected_action_type)
          {
            fail(expected_label + " result.action_type mismatch");
          }
          if (payload.contains("correlation_id") ||
              action_entry.contains("correlation_id") ||
              result_entry.contains("correlation_id"))
          {
            fail(expected_label + " unexpectedly contained correlation_id");
          }
          return;
        }
        fail("missing agent.action event for " + expected_label);
      };

      require_agent_correlation("node.create", "agent-parent-create", "Parent Pane", "");
      require_agent_correlation("node.update", "agent-child-minimize", "", child_node_id);
      require_agent_correlation("node.delete", "agent-delete-target-remove", "", delete_target_node_id);
      require_agent_no_correlation("edge.create", "edge.create", "", "");

      const auto replay_db_path = base / "replay" / "workspace" / "integritellent.db";
      aw::util::EnsureDir(replay_db_path.parent_path());
      aw::store::StoreDb replay_db(aw::store::StoreDbConfig{replay_db_path});
      const auto replay_open = replay_db.Open();
      if (!replay_open.ok)
      {
        fail(replay_open.error.empty() ? "failed to open replay db" : replay_open.error);
      }
      aw::store::StoreApi replay_api(&replay_db);
      aw::store::WorkspaceRow replay_workspace;
      if (!replay_api.CreateWorkspace("Agent Replay", std::nullopt, std::nullopt, true,
                                      &replay_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace replay failed" : err);
      }

      const auto replay_descriptor_json =
          descriptor_json_for("builtin.agent.actions.replay");
      AgentReplayCommandDeps replay_deps;
      replay_deps.load_ui_settings = load_ui_settings_from_disk;
      replay_deps.apply_world_action = apply_world_action_response;
      const auto replay_response = BuildAgentReplayCommandResponse(
          replay_api,
          nlohmann::json{
              {"from_cursor", 0},
              {"limit", 200},
              {"target_workspace_id", replay_workspace.workspace_id},
          },
          replay_descriptor_json,
          replay_deps);
      const auto replay_envelope = parse_capability_command_envelope(
          replay_response,
          "builtin.agent.actions.replay",
          "agent capability.actions.replay");
      const auto &replay_result_payload = replay_envelope.at("payload").at("result");
      const int replay_applied = replay_result_payload.value("applied_count", -1);
      const int replay_failed = replay_result_payload.value("failed_count", -1);
      if (replay_applied != action_event_count || replay_failed != 0 ||
          replay_result_payload.value("target_workspace_id", std::string()) != replay_workspace.workspace_id)
      {
        fail("agent capability.actions.replay result payload mismatch");
      }

      std::vector<aw::store::DesktopNodeRow> replay_nodes;
      if (!replay_api.ListDesktopNodes(replay_workspace.workspace_id, &replay_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes replay failed" : err);
      }
      std::vector<aw::store::DesktopEdgeRow> replay_edges;
      if (!replay_api.ListDesktopEdges(replay_workspace.workspace_id, &replay_edges, &err))
      {
        fail(err.empty() ? "ListDesktopEdges replay failed" : err);
      }
      const auto minimized_replay_count = std::count_if(
          replay_nodes.begin(), replay_nodes.end(),
          [](const aw::store::DesktopNodeRow &row)
          { return row.state == "minimized"; });
      const auto deleted_source_count = std::count_if(
          source_nodes.begin(), source_nodes.end(),
          [&](const aw::store::DesktopNodeRow &row)
          { return row.node_id == delete_target_node_id; });
      const auto deleted_replay_count = std::count_if(
          replay_nodes.begin(), replay_nodes.end(),
          [&](const aw::store::DesktopNodeRow &row)
          {
            return row.title.has_value() && row.title.value() == "Delete Target";
          });

      if (source_nodes.size() != replay_nodes.size() ||
          source_edges.size() != replay_edges.size() ||
          minimized_source_count != minimized_replay_count)
      {
        fail("replay result diverges from source state");
      }
      if (deleted_source_count != 0 || deleted_replay_count != 0)
      {
        fail("deleted replay target still exists after agent action replay");
      }

      lines.push_back("source_workspace_id=" + source_workspace.workspace_id);
      lines.push_back("replay_workspace_id=" + replay_workspace.workspace_id);
      lines.push_back("source_nodes=" + std::to_string(source_nodes.size()));
      lines.push_back("source_edges=" + std::to_string(source_edges.size()));
      lines.push_back("replay_nodes=" + std::to_string(replay_nodes.size()));
      lines.push_back("replay_edges=" + std::to_string(replay_edges.size()));
      lines.push_back("action_events=" + std::to_string(action_event_count));
      lines.push_back("event_cursor=" + std::to_string(next_cursor));
      lines.push_back("replay_applied=" + std::to_string(replay_applied));
      lines.push_back("replay_failed=" + std::to_string(replay_failed));
      lines.push_back("minimized_nodes_source=" + std::to_string(minimized_source_count));
      lines.push_back("minimized_nodes_replay=" + std::to_string(minimized_replay_count));
      lines.push_back("deleted_target_node_id=" + delete_target_node_id);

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
    report_text += std::string("agent_audit_selfcheck=") + (ok ? "PASS" : "FAIL");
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
        ShareWriteTextFile(*out_dir / "agent_audit_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

} // namespace aw::runner::shared
