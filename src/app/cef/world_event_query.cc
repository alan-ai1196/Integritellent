#include "app/cef/world_event_query.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "util/app_paths.h"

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

  IpcResponse BuildWorldEventsQueryResponse(int64_t cursor, int limit)
  {
    static std::atomic<uint64_t> g_world_sub_seq{0};
    const auto seq = ++g_world_sub_seq;

    integrations::AgentAuditConfig config;
    config.log_path = util::GetActionsLogPath();
    const auto log_path = config.log_path;
    integrations::AgentEventReadOptions opts;
    opts.cursor = std::max<int64_t>(0, cursor);
    opts.limit = limit;
    opts.include_agent = false;
    opts.include_user = false;
    opts.include_collab = false;
    opts.include_world = true;

    std::vector<integrations::AgentAuditEvent> events;
    int64_t next_cursor = opts.cursor;
    std::string err;
    if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err))
    {
      return ErrorResponse(500, err.empty() ? "world events query failed" : err);
    }

    nlohmann::json resp = nlohmann::json::object();
    resp["ok"] = true;
    resp["subscription_id"] = "world_sub_" + std::to_string(seq);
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
    resp["actions_log_path"] = PathToUtf8(log_path);
    const auto envelope = aw::engine::contracts::MakeEnvelope(
        "query",
        "world.events",
        aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
        aw::engine::contracts::EnvelopeActor{"system", "world-runtime"},
        nlohmann::json::object(),
        nlohmann::json{
            {"entity_type", "event_stream"},
            {"entity_id", "world"},
        },
        std::move(resp),
        nlohmann::json{{"query_name", "world.events.query"}},
        std::nullopt,
        std::nullopt,
        "qry");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
  }

} // namespace aw
