#include "app/agent_audit_config_command.h"

#include <optional>
#include <string>

#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "util/app_paths.h"
#include "util/fs.h"

namespace aw
{

  IpcResponse BuildAgentAuditConfigureCommandResponse(
      const nlohmann::json &input,
      const nlohmann::json &descriptor_json,
      const AgentAuditConfigureCommandDeps &deps,
      std::optional<std::string> correlation_id,
      std::optional<std::string> trace_id)
  {
    auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    auto config = integrations::ParseAgentAuditConfig(settings);
    if (input.contains("log_path"))
    {
      if (!input.at("log_path").is_string())
      {
        return ErrorResponse(400, "capability.invoke: log_path must be string");
      }
      const auto log_path_text = input.at("log_path").get<std::string>();
      if (log_path_text.empty())
      {
        config.log_path = util::GetActionsLogPath();
        config.user_managed_path = false;
      }
      else
      {
        config.log_path = util::Utf8ToPath(log_path_text);
        config.user_managed_path = true;
      }
    }
    if (input.contains("audit_state_reads"))
    {
      if (!input.at("audit_state_reads").is_boolean())
      {
        return ErrorResponse(400, "capability.invoke: audit_state_reads must be boolean");
      }
      config.audit_state_reads = input.at("audit_state_reads").get<bool>();
    }
    if (input.contains("audit_user_events"))
    {
      if (!input.at("audit_user_events").is_boolean())
      {
        return ErrorResponse(400, "capability.invoke: audit_user_events must be boolean");
      }
      config.audit_user_events = input.at("audit_user_events").get<bool>();
    }
    if (input.contains("audit_collab_events"))
    {
      if (!input.at("audit_collab_events").is_boolean())
      {
        return ErrorResponse(400, "capability.invoke: audit_collab_events must be boolean");
      }
      config.audit_collab_events = input.at("audit_collab_events").get<bool>();
    }
    integrations::ApplyAgentAuditConfigToSettings(config, &settings);
    std::string err;
    if (!deps.write_ui_settings || !deps.write_ui_settings(settings, &err))
    {
      return ErrorResponse(500, err.empty() ? "capability.invoke: failed to persist agent audit settings"
                                            : err);
    }

    nlohmann::json meta = nlohmann::json{
        {"source_method", "capability.invoke"},
        {"descriptor", descriptor_json},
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
        nlohmann::json{{"capability_id", "builtin.agent.audit.configure"}},
        nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.audit.configure"}},
        nlohmann::json{
            {"ok", true},
            {"capability_id", "builtin.agent.audit.configure"},
            {"input", input},
            {"result", nlohmann::json{
                {"audit_log_path", util::PathToUtf8(config.log_path)},
                {"audit_log_user_managed", config.user_managed_path},
                {"audit_state_reads", config.audit_state_reads},
                {"audit_user_events", config.audit_user_events},
                {"audit_collab_events", config.audit_collab_events},
                {"gc_managed", !config.user_managed_path},
            }},
        },
        std::move(meta),
        std::move(correlation_id),
        std::nullopt,
        "cmd");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(command_envelope));
  }

} // namespace aw
