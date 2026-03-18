#include "contracts/action_envelope.h"

namespace aw::engine::contracts
{
  namespace
  {

    std::optional<std::string> OptString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

  } // namespace

  std::string ActionTypeToEventName(const std::string &action_type)
  {
    const auto dot = action_type.rfind('.');
    if (dot == std::string::npos)
    {
      return action_type;
    }
    const auto prefix = action_type.substr(0, dot);
    const auto verb = action_type.substr(dot + 1);
    if (verb == "create")
    {
      return prefix + ".created";
    }
    if (verb == "update")
    {
      return prefix + ".updated";
    }
    if (verb == "delete")
    {
      return prefix + ".deleted";
    }
    return action_type;
  }

  nlohmann::json BuildActionContext(const nlohmann::json &action,
                                    const nlohmann::json &result)
  {
    nlohmann::json context = nlohmann::json::object();
    if (const auto workspace_id = OptString(action, "workspace_id"))
    {
      context["workspace_id"] = *workspace_id;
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
  }

  nlohmann::json BuildActionTarget(const std::string &action_type,
                                   const nlohmann::json &action,
                                   const nlohmann::json &result)
  {
    nlohmann::json target = nlohmann::json::object();
    if (action_type.rfind("node.", 0) == 0)
    {
      target["entity_type"] = "node";
      if (const auto node_id = OptString(action, "node_id"))
      {
        target["entity_id"] = *node_id;
      }
      else if (result.contains("node") && result.at("node").is_object() &&
               result.at("node").contains("node_id") && result.at("node").at("node_id").is_string())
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
      if (const auto edge_id = OptString(action, "edge_id"))
      {
        target["entity_id"] = *edge_id;
      }
      else if (result.contains("edge") && result.at("edge").is_object() &&
               result.at("edge").contains("edge_id") && result.at("edge").at("edge_id").is_string())
      {
        target["entity_id"] = result.at("edge").at("edge_id").get<std::string>();
      }
      else if (result.contains("deleted_edge_id") && result.at("deleted_edge_id").is_string())
      {
        target["entity_id"] = result.at("deleted_edge_id").get<std::string>();
      }
    }
    return target;
  }

  std::optional<std::string> ResolveActionCorrelationId(const nlohmann::json &action,
                                                        const nlohmann::json &result)
  {
    if (const auto correlation_id = OptString(action, "correlation_id"))
    {
      return correlation_id;
    }
    if (result.contains("correlation_id") && result.at("correlation_id").is_string())
    {
      return result.at("correlation_id").get<std::string>();
    }
    return std::nullopt;
  }

  nlohmann::json BuildActionMessagePayload(const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           bool ok,
                                           std::optional<int> error_code,
                                           std::optional<std::string> error,
                                           std::optional<std::string> agent_id)
  {
    nlohmann::json payload = nlohmann::json::object();
    payload["ok"] = ok;
    payload["action"] = action;
    payload["result"] = result;
    if (agent_id)
    {
      payload["agent_id"] = *agent_id;
    }
    if (error_code)
    {
      payload["error_code"] = *error_code;
    }
    if (error && !error->empty())
    {
      payload["error"] = *error;
    }
    return payload;
  }

  Envelope MakeActionCommandEnvelope(const nlohmann::json &action,
                                     const nlohmann::json &result,
                                     bool ok,
                                     EnvelopeSource source,
                                     EnvelopeActor actor,
                                     nlohmann::json meta,
                                     std::optional<int> error_code,
                                     std::optional<std::string> error,
                                     std::optional<std::string> correlation_id,
                                     std::optional<std::string> causation_id,
                                     std::optional<std::string> agent_id)
  {
    const auto action_type = action.value("type", std::string("unknown"));
    return MakeEnvelope("command",
                        action_type,
                        std::move(source),
                        std::move(actor),
                        BuildActionContext(action, result),
                        BuildActionTarget(action_type, action, result),
                        BuildActionMessagePayload(action, result, ok, error_code, error, agent_id),
                        std::move(meta),
                        std::move(correlation_id),
                        std::move(causation_id),
                        "cmd");
  }

  Envelope MakeActionEventEnvelope(const nlohmann::json &action,
                                   const nlohmann::json &result,
                                   bool ok,
                                   EnvelopeSource source,
                                   EnvelopeActor actor,
                                   nlohmann::json meta,
                                   std::optional<int> error_code,
                                   std::optional<std::string> error,
                                   std::optional<std::string> correlation_id,
                                   std::optional<std::string> causation_id,
                                   std::optional<std::string> agent_id)
  {
    const auto action_type = action.value("type", std::string("unknown"));
    return MakeEnvelope("event",
                        ActionTypeToEventName(action_type),
                        std::move(source),
                        std::move(actor),
                        BuildActionContext(action, result),
                        BuildActionTarget(action_type, action, result),
                        BuildActionMessagePayload(action, result, ok, error_code, error, agent_id),
                        std::move(meta),
                        std::move(correlation_id),
                        std::move(causation_id),
                        "evt");
  }

} // namespace aw::engine::contracts
