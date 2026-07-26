#include "app/agent_state_query.h"

#include "integrations/agent_runtime.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw
{

  IpcResponse BuildAgentStateQueryResponse(store::StoreApi &api,
                                           const std::string &requested_workspace_id,
                                           bool has_requested_audit_read,
                                           bool requested_audit_read,
                                           const AgentStateQueryDeps &deps)
  {
    if (!deps.build_world_state_response)
    {
      return ErrorResponse(500, "build_world_state_response dependency not configured");
    }
    if (!deps.append_agent_audit)
    {
      return ErrorResponse(500, "append_agent_audit dependency not configured");
    }
    auto response = deps.build_world_state_response(api, requested_workspace_id);
    if (!response.ok)
    {
      return response;
    }

    nlohmann::json payload;
    try
    {
      payload = util::ParseJsonOrThrow(response.payload);
    }
    catch (...)
    {
      return ErrorResponse(500, "agent.state.query: invalid internal payload");
    }
    if (!payload.is_object() ||
        payload.value("message_type", std::string()) != "query" ||
        !payload.contains("payload") ||
        !payload.at("payload").is_object())
    {
      return ErrorResponse(500, "agent.state.query: invalid envelope payload");
    }
    if (!payload.contains("meta") || !payload.at("meta").is_object())
    {
      payload["meta"] = nlohmann::json::object();
    }
    payload["meta"]["agent_api_version"] = "v1";
    payload["meta"]["state_scope"] = "full";
    auto &state_payload = payload["payload"];

    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    const auto config = integrations::ParseAgentAuditConfig(settings);
    const bool should_audit_read = has_requested_audit_read
                                       ? requested_audit_read
                                       : config.audit_state_reads;
    if (should_audit_read)
    {
      nlohmann::json audit_payload = nlohmann::json::object();
      audit_payload["workspace_id"] =
          state_payload.contains("workspace_id") ? state_payload.at("workspace_id")
                                                 : nlohmann::json(nullptr);
      const auto node_count =
          state_payload.contains("nodes") && state_payload.at("nodes").is_array()
              ? state_payload.at("nodes").size()
              : static_cast<size_t>(0);
      const auto edge_count =
          state_payload.contains("edges") && state_payload.at("edges").is_array()
              ? state_payload.at("edges").size()
              : static_cast<size_t>(0);
      audit_payload["node_count"] = node_count;
      audit_payload["edge_count"] = edge_count;
      deps.append_agent_audit(settings, "agent.state_read", audit_payload);
    }

    try
    {
      response.payload = util::DumpCanonical(payload);
    }
    catch (const std::exception &e)
    {
      return ErrorResponse(500, e.what());
    }
    return response;
  }

} // namespace aw
