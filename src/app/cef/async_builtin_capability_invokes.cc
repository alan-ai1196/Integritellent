#include "app/cef/async_builtin_capability_invokes.h"

#include "app/cef/agent_audit_config_command.h"
#include "app/cef/agent_replay_command.h"
#include "app/cef/capability_registry_support.h"
#include "app/cef/storage_gc_command.h"
#include "contracts/capability_descriptor.h"
#include "contracts/envelope.h"
#include "store/store_worker.h"
#include "util/json.h"
#include "util/json_canon.h"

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

  bool TryHandleAsyncBuiltinCapabilityInvoke(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      IpcAsyncDeps async_deps,
      const CapabilityHandlerDeps &deps,
      const AsyncBuiltinCapabilityInvokeDeps &invoke_deps)
  {
    if (capability_id == "builtin.agent.actions.replay")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto input = params.value("input", nlohmann::json::object());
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
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
      AgentReplayCommandDeps replay_deps;
      replay_deps.load_ui_settings = [deps]()
      { return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object(); };
      replay_deps.apply_world_action = deps.apply_world_action;
      auto future = worker->Post([input, descriptor_json, replay_deps, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        return BuildAgentReplayCommandResponse(api, input, descriptor_json, replay_deps, correlation_id, trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (capability_id == "builtin.agent.audit.configure")
    {
      const auto input = params.value("input", nlohmann::json::object());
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
      AgentAuditConfigureCommandDeps command_deps;
      command_deps.load_ui_settings = [deps]()
      { return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object(); };
      command_deps.write_ui_settings = deps.write_ui_settings;
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
      const auto response = BuildAgentAuditConfigureCommandResponse(
          input,
          aw::engine::contracts::CapabilityDescriptorToJson(descriptor),
          command_deps,
          correlation_id,
          trace_id);
      if (!response.ok)
      {
        callback->Failure(response.error_code, response.error.c_str());
        return true;
      }
      callback->Success(response.payload);
      return true;
    }

    if (capability_id == "builtin.storage.gc.run")
    {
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
      StorageGcCommandDeps command_deps;
      command_deps.load_ui_settings = deps.load_ui_settings;
      command_deps.write_ui_settings = deps.write_ui_settings;
      command_deps.build_storage_usage_json = deps.build_storage_usage_json;
      const auto input = params.value("input", nlohmann::json::object());
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
      const auto response = BuildStorageGcCommandResponse(input, command_deps);
      if (!response.ok)
      {
        callback->Failure(response.error_code, response.error.c_str());
        return true;
      }
      nlohmann::json result_payload;
      try
      {
        result_payload = util::ParseJsonOrThrow(response.payload);
      }
      catch (...)
      {
        callback->Failure(500, "capability.invoke: invalid storage gc response");
        return true;
      }
      nlohmann::json meta = nlohmann::json{
          {"source_method", "capability.invoke"},
          {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto command_envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          "capability.invoke",
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          nlohmann::json{{"capability_id", capability_id}},
          nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
          nlohmann::json{
              {"ok", true},
              {"capability_id", capability_id},
              {"input", input},
              {"result", result_payload},
          },
          std::move(meta),
          correlation_id,
          std::nullopt,
          "cmd");
      callback->Success(util::DumpCanonical(aw::engine::contracts::EnvelopeToJson(command_envelope)));
      return true;
    }

    return false;
  }

} // namespace aw
