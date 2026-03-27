#include "app/cef/agent_action_invoke_capability.h"

#include <optional>

#include "app/cef/agent_action_command.h"
#include "app/cef/capability_registry_support.h"
#include "contracts/capability_descriptor.h"
#include "contracts/envelope.h"
#include "store/store_worker.h"

namespace aw
{
  namespace
  {

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

  } // namespace

  bool TryHandleAgentActionInvokeCapability(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      IpcAsyncDeps async_deps,
      const CapabilityHandlerDeps &deps,
      const AgentActionInvokeCapabilityDeps &invoke_deps)
  {
    if (capability_id != "builtin.agent.action.apply")
    {
      return false;
    }

    auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
    if (!worker)
    {
      callback->Failure(409, "store worker not ready");
      return true;
    }
    const auto input = params.value("input", nlohmann::json::object());
    if (!input.contains("action") || !input.at("action").is_object())
    {
      callback->Failure(400, "capability.invoke: agent action input.action must be object");
      return true;
    }
    aw::engine::runtime::CapabilityRegistry registry;
    aw::engine::contracts::CapabilityDescriptor descriptor;
    std::string resolve_err;
    if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
    {
      callback->Failure(404, resolve_err.c_str());
      return true;
    }
    if (!invoke_deps.enforce_policy_decision(
            "capability.invoke", descriptor, params, deps, callback))
    {
      return true;
    }
    const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
    const auto action = input.at("action");
    const auto agent_id = input.value("agent_id", std::string("default-agent"));
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");
    auto future = worker->Post([deps,
                                input,
                                action,
                                agent_id,
                                correlation_id,
                                trace_id,
                                descriptor_json,
                                append_capability_invocation_audit = invoke_deps.append_capability_invocation_audit](aw::store::StoreApi &api)
                               {
      AgentActionCommandResult execution;
      std::string exec_err;
      AgentActionCommandDeps command_deps;
      command_deps.apply_world_action = deps.apply_world_action;
      command_deps.load_ui_settings = [deps]() {
        return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
      };
      command_deps.append_world_audit = deps.append_world_audit;
      command_deps.append_agent_audit = deps.append_agent_audit;
      command_deps.detach_deleted_pane = deps.detach_deleted_pane;
      if (!ExecuteAgentActionCommand(api,
                                     action,
                                     agent_id,
                                     command_deps,
                                     &execution,
                                     &exec_err,
                                     correlation_id))
      {
        return ErrorResponse(500, exec_err.empty() ? "agent action execution failed" : exec_err);
      }

      const auto capability_payload = nlohmann::json{
          {"ok", execution.ok},
          {"capability_id", std::string("builtin.agent.action.apply")},
          {"input", input},
          {"result", execution.response_payload},
          {"error_code", execution.ok ? nlohmann::json(nullptr)
                                       : nlohmann::json(execution.error_code.value_or(500))},
          {"error", execution.ok ? nlohmann::json(nullptr)
                                  : nlohmann::json(execution.error.value_or(std::string()))},
      };
      nlohmann::json meta = nlohmann::json{
          {"source_method", "capability.invoke"},
          {"descriptor", descriptor_json},
      };
      if (trace_id && !trace_id->empty()) {
        meta["trace_id"] = *trace_id;
      }
      const auto capability_command_envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          "capability.invoke",
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          nlohmann::json{{"capability_id", "builtin.agent.action.apply"}},
          nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.action.apply"}},
          capability_payload,
          std::move(meta),
          execution.correlation_id,
          std::nullopt,
          "cmd");
      if (append_capability_invocation_audit)
      {
        append_capability_invocation_audit("builtin.agent.action.apply",
                                           input,
                                           execution.response_payload,
                                           execution.ok,
                                           execution.error_code,
                                           execution.error,
                                           execution.correlation_id,
                                           capability_command_envelope.message_id);
      }
      return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_command_envelope)); });

    StartAsyncResponse(callback, std::move(future), std::move(async_deps));
    return true;
  }

} // namespace aw
