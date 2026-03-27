#include "app/cef/async_builtin_capability_queries.h"

#include <future>
#include <optional>

#include "app/cef/agent_state_query.h"
#include "app/cef/capability_registry_support.h"
#include "app/cef/event_stream_query.h"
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

  bool TryHandleAsyncBuiltinCapabilityQuery(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      IpcAsyncDeps async_deps,
      const CapabilityHandlerDeps &deps,
      const AsyncBuiltinCapabilityQueryDeps &query_deps)
  {
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");

    if (capability_id == "builtin.event.stream.query")
    {
      aw::engine::runtime::CapabilityRegistry registry;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string resolve_err;
      if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
      {
        callback->Failure(404, resolve_err.c_str());
        return true;
      }
      if (!query_deps.enforce_policy_decision(
              "capability.query", descriptor, params, deps, callback))
      {
        return true;
      }
      const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
      const auto input = params.value("input", nlohmann::json::object());
      auto future = std::async(std::launch::async, [deps, input, descriptor_json, correlation_id, trace_id]()
                               {
        EventStreamQueryDeps event_query_deps;
        event_query_deps.load_ui_settings = [deps]() {
          return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
        };
        const auto response = BuildEventStreamQueryResponse(input, event_query_deps);
        if (!response.ok)
        {
          return response;
        }
        nlohmann::json envelope_json;
        try
        {
          envelope_json = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          return ErrorResponse(500, "capability.query: invalid world events envelope");
        }
        const auto result_payload = envelope_json.contains("payload") && envelope_json.at("payload").is_object()
                                        ? envelope_json.at("payload")
                                        : nlohmann::json::object();
        nlohmann::json meta = nlohmann::json{
            {"source_method", "capability.query"},
            {"descriptor", descriptor_json},
        };
        if (trace_id && !trace_id->empty()) {
          meta["trace_id"] = *trace_id;
        }
        const auto capability_query_envelope = aw::engine::contracts::MakeEnvelope(
            "query",
            "capability.query",
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"capability_id", "builtin.event.stream.query"}},
            nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.event.stream.query"}},
            nlohmann::json{
                {"ok", true},
                {"capability_id", "builtin.event.stream.query"},
                {"input", input},
                {"result", result_payload},
            },
            std::move(meta),
            correlation_id,
            std::nullopt,
            "qry");
        return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_query_envelope)); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (capability_id == "builtin.agent.state.query")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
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
      if (!query_deps.enforce_policy_decision(
              "capability.query", descriptor, params, deps, callback))
      {
        return true;
      }
      const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
      const auto input = params.value("input", nlohmann::json::object());
      const auto requested_workspace_id = input.value("workspace_id", std::string());
      const bool requested_audit_read = input.value("audit_read", false);
      const bool has_requested_audit_read = input.contains("audit_read");
      auto future = worker->Post([deps,
                                  input,
                                  descriptor_json,
                                  requested_workspace_id,
                                  requested_audit_read,
                                  has_requested_audit_read,
                                  correlation_id,
                                  trace_id](aw::store::StoreApi &api)
                                 {
        AgentStateQueryDeps state_query_deps;
        state_query_deps.build_world_state_response = deps.build_world_state_response;
        state_query_deps.load_ui_settings = [deps]() {
          return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
        };
        state_query_deps.append_agent_audit = deps.append_agent_audit;
        auto response = BuildAgentStateQueryResponse(api,
                                                     requested_workspace_id,
                                                     has_requested_audit_read,
                                                     requested_audit_read,
                                                     state_query_deps);
        if (!response.ok)
        {
          return response;
        }

        nlohmann::json envelope_json;
        try
        {
          envelope_json = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          return ErrorResponse(500, "capability.query: invalid agent state envelope");
        }

        const auto result_payload = envelope_json.contains("payload") && envelope_json.at("payload").is_object()
                                        ? envelope_json.at("payload")
                                        : nlohmann::json::object();
        const auto result_meta = envelope_json.contains("meta") && envelope_json.at("meta").is_object()
                                     ? envelope_json.at("meta")
                                     : nlohmann::json::object();
        nlohmann::json meta = nlohmann::json{
            {"source_method", "capability.query"},
            {"descriptor", descriptor_json},
        };
        if (trace_id && !trace_id->empty()) {
          meta["trace_id"] = *trace_id;
        }
        const auto capability_query_envelope = aw::engine::contracts::MakeEnvelope(
            "query",
            "capability.query",
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"capability_id", "builtin.agent.state.query"}},
            nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.state.query"}},
            nlohmann::json{
                {"ok", true},
                {"capability_id", "builtin.agent.state.query"},
                {"input", input},
                {"result", result_payload},
                {"result_meta", result_meta},
            },
            std::move(meta),
            correlation_id,
            std::nullopt,
            "qry");
        return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_query_envelope)); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
