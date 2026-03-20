#include "app/cef/event_stream_query.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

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

  IpcResponse BuildEventStreamQueryResponse(const nlohmann::json &input,
                                            const EventStreamQueryDeps &deps)
  {
    static std::atomic<uint64_t> g_event_stream_seq{0};
    const auto seq = ++g_event_stream_seq;

    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    const auto config = integrations::ParseAgentAuditConfig(settings);

    integrations::AgentEventReadOptions opts;
    opts.cursor = std::max<int64_t>(0, input.value("cursor", 0ll));
    opts.limit = input.value("limit", 100);
    opts.include_world = input.value("include_world_events", true);
    opts.include_agent = input.value("include_agent_events", true);
    opts.include_user = input.contains("include_user_events")
                            ? input.value("include_user_events", false)
                            : config.audit_user_events;
    opts.include_collab = input.contains("include_collab_events")
                              ? input.value("include_collab_events", false)
                              : config.audit_collab_events;

    std::vector<integrations::AgentAuditEvent> events;
    int64_t next_cursor = opts.cursor;
    std::string err;
    if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err))
    {
      return ErrorResponse(500, err.empty() ? "event stream query failed" : err);
    }

    nlohmann::json resp = nlohmann::json::object();
    resp["ok"] = true;
    resp["subscription_id"] = "event_sub_" + std::to_string(seq);
    resp["mode"] = "poll_jsonl_cursor";
    resp["cursor"] = opts.cursor;
    resp["next_cursor"] = next_cursor;
    resp["include_world_events"] = opts.include_world;
    resp["include_agent_events"] = opts.include_agent;
    resp["include_user_events"] = opts.include_user;
    resp["include_collab_events"] = opts.include_collab;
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
        "event.stream",
        aw::engine::contracts::EnvelopeSource{"runtime", "event-stream-runtime"},
        aw::engine::contracts::EnvelopeActor{"system", "event-stream-runtime"},
        nlohmann::json::object(),
        nlohmann::json{
            {"entity_type", "event_stream"},
            {"entity_id", "runtime"},
        },
        std::move(resp),
        nlohmann::json{{"query_name", "event.stream.query"}},
        std::nullopt,
        std::nullopt,
        "qry");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
  }

} // namespace aw
