#include "app/cef/ipc_desktop_graph_handler.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include "contracts/action_envelope.h"
#include "integrations/agent_runtime.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/json.h"
#include "util/json_canon.h"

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
      auto future = worker->Post([deps, requested_workspace_id](aw::store::StoreApi &api)
                                 { return deps.build_world_state_response(api, requested_workspace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "world.events.poll")
    {
      static std::atomic<uint64_t> g_world_sub_seq{0};
      const auto seq = ++g_world_sub_seq;
      const int64_t cursor = std::max<int64_t>(0, params.value("cursor", 0ll));
      const int limit = params.value("limit", 100);

      auto future = std::async(std::launch::async, [seq, cursor, limit]()
                               {
        integrations::AgentAuditConfig config;
        config.log_path = util::GetActionsLogPath();
        const auto log_path = config.log_path;
        integrations::AgentEventReadOptions opts;
        opts.cursor = cursor;
        opts.limit = limit;
        opts.include_agent = false;
        opts.include_user = false;
        opts.include_collab = false;
        opts.include_world = true;
        std::vector<integrations::AgentAuditEvent> events;
        int64_t next_cursor = cursor;
        std::string err;
        if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err)) {
          return ErrorResponse(500, err.empty() ? "world.events.poll failed" : err);
        }

        nlohmann::json resp = nlohmann::json::object();
        resp["ok"] = true;
        resp["subscription_id"] = "world_sub_" + std::to_string(seq);
        resp["mode"] = "poll_jsonl_cursor";
        resp["cursor"] = cursor;
        resp["next_cursor"] = next_cursor;
        resp["events"] = nlohmann::json::array();
        for (const auto &event : events) {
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
            nlohmann::json{{"query_name", "world.events.poll"}},
            std::nullopt,
            std::nullopt,
            "qry");
        return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope)); });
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
      const auto action = params.at("action");
      auto future = worker->Post([deps, action](aw::store::StoreApi &api)
                                 {
        auto response = deps.apply_world_action(api, action);
        nlohmann::json response_payload = nlohmann::json::object();
        if (!response.payload.empty()) {
          try {
            response_payload = util::ParseJsonStrict(response.payload);
          } catch (...) {
            response_payload = nlohmann::json::object();
          }
        }
        const auto correlation_id =
            aw::engine::contracts::ResolveActionCorrelationId(action, response_payload);
        const auto command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
            action,
            response_payload,
            response.ok,
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            response.ok ? std::nullopt : std::optional<int>(response.error_code),
            response.ok ? std::nullopt : std::optional<std::string>(response.error),
            correlation_id);
        const auto event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
            action,
            response_payload,
            response.ok,
            aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            response.ok ? std::nullopt : std::optional<int>(response.error_code),
            response.ok ? std::nullopt : std::optional<std::string>(response.error),
            correlation_id,
            command_envelope.message_id);
        deps.append_world_audit("world.action", "world_api",
                                aw::engine::contracts::EnvelopeToJson(event_envelope));
        return OkResponse(aw::engine::contracts::EnvelopeToJson(command_envelope)); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
