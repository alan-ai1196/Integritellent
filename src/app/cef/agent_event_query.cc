#include "app/cef/agent_event_query.h"

#include <algorithm>
#include <filesystem>

#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"

namespace aw
{
  namespace
  {

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t c : u8)
      {
        out.push_back(static_cast<char>(c));
      }
      return out;
    }

  } // namespace

  IpcResponse BuildAgentEventsQueryResponse(int64_t cursor,
                                            int limit,
                                            bool has_include_user,
                                            bool has_include_collab,
                                            bool include_user_override,
                                            bool include_collab_override,
                                            const AgentEventQueryDeps &deps)
  {
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    const auto config = integrations::ParseAgentAuditConfig(settings);

    integrations::AgentEventReadOptions opts;
    opts.cursor = std::max<int64_t>(0, cursor);
    opts.limit = limit;
    opts.include_agent = true;
    opts.include_user = has_include_user ? include_user_override : config.audit_user_events;
    opts.include_collab = has_include_collab ? include_collab_override : config.audit_collab_events;

    std::vector<integrations::AgentAuditEvent> events;
    int64_t next_cursor = opts.cursor;
    std::string err;
    if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err))
    {
      return ErrorResponse(500, err.empty() ? "agent events query failed" : err);
    }

    nlohmann::json resp = nlohmann::json::object();
    resp["ok"] = true;
    resp["agent_api_version"] = "v1";
    resp["subscription_id"] = "agent_sub_" + std::to_string(opts.cursor);
    resp["mode"] = "poll_jsonl_cursor";
    resp["cursor"] = opts.cursor;
    resp["next_cursor"] = next_cursor;
    resp["events"] = nlohmann::json::array();
    for (const auto &event : events)
    {
      resp["events"].push_back(nlohmann::json{
          {"seq", event.seq},
          {"entry", event.entry},
      });
    }
    resp["audit_log_path"] = PathToUtf8(config.log_path);
    resp["audit_log_user_managed"] = config.user_managed_path;
    const auto envelope = aw::engine::contracts::MakeEnvelope(
        "query",
        "agent.events",
        aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
        aw::engine::contracts::EnvelopeActor{"agent", "default-agent"},
        nlohmann::json::object(),
        nlohmann::json{
            {"entity_type", "event_stream"},
            {"entity_id", "agent"},
        },
        std::move(resp),
        nlohmann::json{{"query_name", "agent.events.query"}},
        std::nullopt,
        std::nullopt,
        "qry");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
  }

} // namespace aw
