#pragma once

#include <optional>
#include <string>
#include <utility>

#include "app/cef/ipc_handler_support.h"
#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "nlohmann/json.hpp"

namespace aw
{

  inline std::optional<std::string> OptionalStringParam(const nlohmann::json &input, const char *key)
  {
    if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
    {
      return std::nullopt;
    }
    return input.at(key).get<std::string>();
  }

  inline IpcResponse BuildInfrastructureQueryEnvelopeResponse(
      const std::string &query_name,
      const std::string &query_scope,
      nlohmann::json payload,
      nlohmann::json context,
      nlohmann::json target,
      std::optional<std::string> correlation_id,
      std::optional<std::string> trace_id)
  {
    nlohmann::json meta = nlohmann::json{
        {"source_method", query_name},
        {"query_plane", "infrastructure"},
        {"infra_scope", query_scope},
    };
    if (trace_id && !trace_id->empty())
    {
      meta["trace_id"] = *trace_id;
    }
    const auto envelope = aw::engine::contracts::MakeEnvelope(
        "query",
        query_name,
        aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        std::move(context),
        std::move(target),
        std::move(payload),
        std::move(meta),
        std::move(correlation_id),
        std::nullopt,
        "qry");
    const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
    audit::GlobalActionLog().Append(nlohmann::json{
        {"ts", envelope.timestamp},
        {"level", "audit"},
        {"channel", query_scope},
        {"kind", query_scope + ".query"},
        {"run_id", query_scope + "_query_api"},
        {"origin", ""},
        {"url", ""},
        {"adapter_id", ""},
        {"state_id", ""},
        {"payload", envelope_json},
    });
    return OkResponse(envelope_json);
  }

  inline IpcResponse BuildInfrastructureCommandEnvelopeResponse(
      const std::string &command_name,
      const std::string &command_scope,
      nlohmann::json payload,
      nlohmann::json context,
      nlohmann::json target,
      std::optional<std::string> correlation_id,
      std::optional<std::string> trace_id)
  {
    nlohmann::json meta = nlohmann::json{
        {"source_method", command_name},
        {"command_plane", "infrastructure"},
        {"infra_scope", command_scope},
    };
    if (trace_id && !trace_id->empty())
    {
      meta["trace_id"] = *trace_id;
    }
    const auto envelope = aw::engine::contracts::MakeEnvelope(
        "command",
        command_name,
        aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        std::move(context),
        std::move(target),
        std::move(payload),
        std::move(meta),
        std::move(correlation_id),
        std::nullopt,
        "cmd");
    const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
    audit::GlobalActionLog().Append(nlohmann::json{
        {"ts", envelope.timestamp},
        {"level", "audit"},
        {"channel", command_scope},
        {"kind", command_scope + ".command"},
        {"run_id", command_scope + "_command_api"},
        {"origin", ""},
        {"url", ""},
        {"adapter_id", ""},
        {"state_id", ""},
        {"payload", envelope_json},
    });
    return OkResponse(envelope_json);
  }

} // namespace aw
