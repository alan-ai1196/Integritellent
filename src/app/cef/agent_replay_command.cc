#include "app/cef/agent_replay_command.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "util/json.h"

namespace aw
{

  IpcResponse BuildAgentReplayCommandResponse(store::StoreApi &api,
                                              const nlohmann::json &input,
                                              const nlohmann::json &descriptor_json,
                                              const AgentReplayCommandDeps &deps,
                                              std::optional<std::string> correlation_id,
                                              std::optional<std::string> trace_id)
  {
    const int64_t from_cursor = std::max<int64_t>(0, input.value("from_cursor", 0ll));
    const int limit = input.value("limit", 500);
    const auto target_workspace_id = input.value("target_workspace_id", std::string());

    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    const auto config = integrations::ParseAgentAuditConfig(settings);

    integrations::AgentEventReadOptions read_opts;
    read_opts.cursor = from_cursor;
    read_opts.limit = limit;
    read_opts.include_agent = true;
    read_opts.include_user = false;
    read_opts.include_collab = false;

    std::vector<integrations::AgentAuditEvent> events;
    int64_t next_cursor = from_cursor;
    std::string err;
    if (!integrations::ReadAuditEvents(config, read_opts, &events, &next_cursor, &err))
    {
      return ErrorResponse(500, err.empty() ? "agent replay failed to read log" : err);
    }

    integrations::ReplayIdMap id_map;
    int applied = 0;
    int failed = 0;
    nlohmann::json failures = nlohmann::json::array();
    for (const auto &event : events)
    {
      if (!event.entry.is_object())
      {
        continue;
      }
      if (!event.entry.contains("kind") || !event.entry.at("kind").is_string())
      {
        continue;
      }
      if (event.entry.at("kind").get<std::string>() != "agent.action")
      {
        continue;
      }
      const auto payload = event.entry.value("payload", nlohmann::json::object());
      if (!payload.is_object() || !payload.contains("payload") ||
          !payload.at("payload").is_object() ||
          !payload.at("payload").contains("action") ||
          !payload.at("payload").at("action").is_object())
      {
        continue;
      }

      auto action = payload.at("payload").at("action");
      integrations::RewriteActionIdsForReplay(&action, id_map);
      if (!target_workspace_id.empty() &&
          action.contains("workspace_id") &&
          action.at("workspace_id").is_string())
      {
        action["workspace_id"] = target_workspace_id;
      }

      const auto result = deps.apply_world_action(api, action);
      if (!result.ok)
      {
        failed += 1;
        failures.push_back(nlohmann::json{
            {"seq", event.seq},
            {"error_code", result.error_code},
            {"error", result.error},
        });
        continue;
      }
      applied += 1;

      nlohmann::json replay_result;
      try
      {
        replay_result = util::ParseJsonOrThrow(result.payload);
      }
      catch (...)
      {
        replay_result = nlohmann::json::object();
      }
      const auto source_result =
          payload.at("payload").value("result", nlohmann::json::object());
      const auto action_type = action.value("type", "");
      if (action_type == "node.create" &&
          source_result.is_object() &&
          source_result.contains("node") &&
          source_result.at("node").is_object() &&
          source_result.at("node").contains("node_id") &&
          source_result.at("node").at("node_id").is_string() &&
          replay_result.contains("node") &&
          replay_result.at("node").is_object() &&
          replay_result.at("node").contains("node_id") &&
          replay_result.at("node").at("node_id").is_string())
      {
        id_map.node_ids[source_result.at("node").at("node_id").get<std::string>()] =
            replay_result.at("node").at("node_id").get<std::string>();
      }
      if (action_type == "edge.create" &&
          source_result.is_object() &&
          source_result.contains("edge") &&
          source_result.at("edge").is_object() &&
          source_result.at("edge").contains("edge_id") &&
          source_result.at("edge").at("edge_id").is_string() &&
          replay_result.contains("edge") &&
          replay_result.at("edge").is_object() &&
          replay_result.at("edge").contains("edge_id") &&
          replay_result.at("edge").at("edge_id").is_string())
      {
        id_map.edge_ids[source_result.at("edge").at("edge_id").get<std::string>()] =
            replay_result.at("edge").at("edge_id").get<std::string>();
      }
    }

    nlohmann::json replay_result = nlohmann::json::object();
    replay_result["from_cursor"] = from_cursor;
    replay_result["next_cursor"] = next_cursor;
    replay_result["applied_count"] = applied;
    replay_result["failed_count"] = failed;
    replay_result["failures"] = failures;
    replay_result["target_workspace_id"] =
        target_workspace_id.empty() ? nlohmann::json(nullptr)
                                    : nlohmann::json(target_workspace_id);

    nlohmann::json meta = nlohmann::json{
        {"source_method", "capability.invoke"},
        {"descriptor", descriptor_json},
    };
    if (trace_id && !trace_id->empty())
    {
      meta["trace_id"] = *trace_id;
    }

    const auto capability_command_envelope = aw::engine::contracts::MakeEnvelope(
        "command",
        "capability.invoke",
        aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        nlohmann::json{{"capability_id", "builtin.agent.actions.replay"}},
        nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.actions.replay"}},
        nlohmann::json{
            {"ok", true},
            {"capability_id", "builtin.agent.actions.replay"},
            {"input", input},
            {"result", replay_result},
        },
        std::move(meta),
        std::move(correlation_id),
        std::nullopt,
        "cmd");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_command_envelope));
  }

} // namespace aw
