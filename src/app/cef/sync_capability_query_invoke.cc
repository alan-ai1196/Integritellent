#include "app/cef/sync_capability_query_invoke.h"

#include "app/cef/capability_registry_support.h"
#include "app/cef/ipc_handler_support.h"
#include "app/cef/sync_capability_queries.h"
#include "contracts/envelope.h"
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

    void SuccessEnvelope(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                         const std::string &message_type,
                         const std::string &name,
                         nlohmann::json payload,
                         nlohmann::json context = nlohmann::json::object(),
                         nlohmann::json target = nlohmann::json::object(),
                         nlohmann::json meta = nlohmann::json::object(),
                         std::optional<std::string> correlation_id = std::nullopt,
                         std::optional<std::string> causation_id = std::nullopt,
                         const std::string &message_id_prefix = "msg",
                         std::optional<std::string> trace_id = std::nullopt)
    {
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          message_type,
          name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::move(causation_id),
          message_id_prefix);
      callback->Success(util::DumpCanonical(aw::engine::contracts::EnvelopeToJson(envelope)));
    }

  } // namespace

  bool TryHandleSyncCapabilityQueryInvoke(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const CapabilityHandlerDeps &deps)
  {
    const auto sync_query_result =
        TryHandleSyncCapabilityQuery(capability_id, params, deps);
    if (!sync_query_result.handled)
    {
      return false;
    }

    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");
    if (!sync_query_result.response || !sync_query_result.response->ok)
    {
      callback->Failure(
          sync_query_result.response ? sync_query_result.response->error_code : 500,
          sync_query_result.response ? sync_query_result.response->error.c_str()
                                     : "capability.query failed");
      return true;
    }

    aw::engine::contracts::CapabilityDescriptor descriptor;
    std::string resolve_err;
    if (!ResolveCapabilityDescriptor(capability_id, &descriptor, &resolve_err))
    {
      callback->Failure(404, resolve_err.c_str());
      return true;
    }

    nlohmann::json result_payload;
    try
    {
      result_payload = util::ParseJsonOrThrow(sync_query_result.response->payload);
    }
    catch (...)
    {
      callback->Failure(500, "capability.query: invalid synchronous query response");
      return true;
    }

    SuccessEnvelope(callback,
                    "query",
                    "capability.query",
                    nlohmann::json{
                        {"ok", true},
                        {"capability_id", capability_id},
                        {"input", params.value("input", nlohmann::json::object())},
                        {"result", result_payload},
                    },
                    nlohmann::json{{"capability_id", capability_id}},
                    nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                    nlohmann::json{
                        {"source_method", "capability.query"},
                        {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                    },
                    correlation_id,
                    std::nullopt,
                    "qry",
                    trace_id);
    return true;
  }

} // namespace aw
