#include "app/agent_action_command.h"

#include "util/json.h"

namespace aw
{

  bool ExecuteAgentActionCommand(store::StoreApi &api,
                                 const nlohmann::json &action,
                                 const std::string &agent_id,
                                 const AgentActionCommandDeps &deps,
                                 AgentActionCommandResult *out,
                                 std::string *error,
                                 std::optional<std::string> forced_correlation_id)
  {
    if (!out)
    {
      if (error)
      {
        *error = "agent action result output is null";
      }
      return false;
    }
    const char *missing_dep = nullptr;
    if (!deps.apply_world_action)
    {
      missing_dep = "apply_world_action";
    }
    else if (!deps.append_world_audit)
    {
      missing_dep = "append_world_audit";
    }
    else if (!deps.append_agent_audit)
    {
      missing_dep = "append_agent_audit";
    }
    else if (!deps.detach_deleted_pane)
    {
      missing_dep = "detach_deleted_pane";
    }
    if (missing_dep)
    {
      if (error)
      {
        *error = std::string(missing_dep) + " dependency not configured";
      }
      return false;
    }

    auto response = deps.apply_world_action(api, action);
    nlohmann::json response_payload = nlohmann::json::object();
    if (!response.payload.empty())
    {
      try
      {
        response_payload = util::ParseJsonOrThrow(response.payload);
      }
      catch (...)
      {
        response_payload = nlohmann::json::object();
      }
    }

    const auto correlation_id =
        forced_correlation_id ? forced_correlation_id
                              : aw::engine::contracts::ResolveActionCorrelationId(action, response_payload);

    const auto action_command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
        action,
        response_payload,
        response.ok,
        aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
        aw::engine::contracts::EnvelopeActor{"agent", agent_id},
        nlohmann::json{{"source_method", "capability.invoke"}},
        response.ok ? std::nullopt : std::optional<int>(response.error_code),
        response.ok ? std::nullopt : std::optional<std::string>(response.error),
        correlation_id,
        std::nullopt,
        agent_id);
    const auto action_event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
        action,
        response_payload,
        response.ok,
        aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
        aw::engine::contracts::EnvelopeActor{"agent", agent_id},
        nlohmann::json{{"source_method", "capability.invoke"}},
        response.ok ? std::nullopt : std::optional<int>(response.error_code),
        response.ok ? std::nullopt : std::optional<std::string>(response.error),
        correlation_id,
        action_command_envelope.message_id,
        agent_id);
    const auto action_event_envelope_json =
        aw::engine::contracts::EnvelopeToJson(action_event_envelope);
    deps.append_world_audit("world.action", "agent_api", action_event_envelope_json);
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    deps.append_agent_audit(settings, "agent.action", action_event_envelope_json);

    if (response.ok &&
        action.value("type", std::string()) == "node.delete" &&
        response_payload.is_object() &&
        response_payload.contains("deleted_node") &&
        response_payload.at("deleted_node").is_object())
    {
      const auto &deleted_node = response_payload.at("deleted_node");
      const auto node_type = deleted_node.value("node_type", std::string());
      const auto deleted_node_id = deleted_node.value("node_id", std::string());
      if (node_type == "pane" && !deleted_node_id.empty())
      {
        deps.detach_deleted_pane(deleted_node_id);
      }
    }

    out->ok = response.ok;
    out->response_payload = std::move(response_payload);
    out->error_code = response.ok ? std::nullopt : std::optional<int>(response.error_code);
    out->error = response.ok ? std::nullopt : std::optional<std::string>(response.error);
    out->correlation_id = correlation_id;
    return true;
  }

} // namespace aw
