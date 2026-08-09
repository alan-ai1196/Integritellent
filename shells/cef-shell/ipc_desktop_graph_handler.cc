#include "cef-shell/ipc_desktop_graph_handler.h"

#include <optional>
#include <string>

#include "app/ipc_infrastructure_envelope.h"
#include "contracts/action_envelope.h"
#include "store/store_worker.h"
#include "util/json.h"

namespace aw
{
  bool HandleDesktopGraphQuery(const std::string &method,
                               const nlohmann::json &params,
                               CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                               IpcAsyncDeps async_deps,
                               const DesktopGraphHandlerDeps &deps)
  {
    if (method == "world.state.query")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto requested_workspace_id = params.value("workspace_id", "");
      const WorldStateQueryEnvelopeOptions envelope_options{
          OptionalStringParam(params, "correlation_id"),
          OptionalStringParam(params, "causation_id"),
          OptionalStringParam(params, "trace_id"),
      };
      auto future = worker->Post(
          [deps, requested_workspace_id, envelope_options](aw::store::StoreApi &api)
          {
            return deps.build_world_state_response(
                api, requested_workspace_id, envelope_options);
          });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "world.action.apply")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      if (!params.contains("action") || !params.at("action").is_object())
      {
        callback->Failure(400, "world.action.apply: missing action object");
        return true;
      }
      auto action = params.at("action");
      const auto request_correlation_id = OptionalStringParam(params, "correlation_id");
      const auto request_causation_id = OptionalStringParam(params, "causation_id");
      const auto trace_id = OptionalStringParam(params, "trace_id");
      const auto action_correlation_id = OptionalStringParam(action, "correlation_id");
      if (request_correlation_id && action_correlation_id &&
          *request_correlation_id != *action_correlation_id)
      {
        callback->Failure(400, "world.action.apply: conflicting correlation_id values");
        return true;
      }
      if (request_correlation_id && !action_correlation_id)
      {
        action["correlation_id"] = *request_correlation_id;
      }
      auto future = worker->Post([deps, action, request_causation_id, trace_id](aw::store::StoreApi &api)
                                 {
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
                                       aw::engine::contracts::ResolveActionCorrelationId(action, response_payload);
                                   nlohmann::json meta = nlohmann::json{
                                       {"source_method", "world.action.apply"},
                                   };
                                   if (trace_id && !trace_id->empty())
                                   {
                                     meta["trace_id"] = *trace_id;
                                   }
                                   const auto command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
                                       action,
                                       response_payload,
                                       response.ok,
                                       aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                                       aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                                       meta,
                                       response.ok ? std::nullopt : std::optional<int>(response.error_code),
                                       response.ok ? std::nullopt : std::optional<std::string>(response.error),
                                       correlation_id,
                                       request_causation_id);
                                   const auto event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
                                       action,
                                       response_payload,
                                       response.ok,
                                       aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
                                       aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                                       std::move(meta),
                                       response.ok ? std::nullopt : std::optional<int>(response.error_code),
                                       response.ok ? std::nullopt : std::optional<std::string>(response.error),
                                       correlation_id,
                                       command_envelope.message_id);
                                   deps.append_world_audit("world.action", "world_api",
                                                           aw::engine::contracts::EnvelopeToJson(event_envelope));
                                   return OkResponse(aw::engine::contracts::EnvelopeToJson(command_envelope));
                                 });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
