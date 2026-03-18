#include "app/cef/ipc_agent_audit_handler.h"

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
#include "util/fs.h"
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

  bool HandleAgentAuditQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             IpcAsyncDeps async_deps,
                             const AgentAuditHandlerDeps &deps)
  {
    if (method == "agent.state.query")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto requested_workspace_id = params.value("workspace_id", "");
      const bool requested_audit_read = params.value("audit_read", false);
      const bool has_requested_audit_read = params.contains("audit_read");
      auto future = worker->Post([deps, requested_workspace_id,
                                  requested_audit_read, has_requested_audit_read](aw::store::StoreApi &api)
                                 {
        auto response = deps.build_world_state_response(api, requested_workspace_id);
        if (!response.ok) {
          return response;
        }

        nlohmann::json payload;
        try {
          payload = util::ParseJsonStrict(response.payload);
        } catch (...) {
          return ErrorResponse(500, "agent.state.query: invalid internal payload");
        }
        if (!payload.is_object() ||
            payload.value("message_type", std::string()) != "query" ||
            !payload.contains("payload") ||
            !payload.at("payload").is_object())
        {
          return ErrorResponse(500, "agent.state.query: invalid envelope payload");
        }
        if (!payload.contains("meta") || !payload.at("meta").is_object())
        {
          payload["meta"] = nlohmann::json::object();
        }
        payload["meta"]["agent_api_version"] = "v1";
        payload["meta"]["state_scope"] = "full";
        auto &state_payload = payload["payload"];

        const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        const auto config = integrations::ParseAgentAuditConfig(settings);
        const bool should_audit_read = has_requested_audit_read
                                           ? requested_audit_read
                                           : config.audit_state_reads;
        if (should_audit_read) {
          nlohmann::json audit_payload = nlohmann::json::object();
          audit_payload["workspace_id"] =
              state_payload.contains("workspace_id") ? state_payload.at("workspace_id")
                                                     : nlohmann::json(nullptr);
          const auto node_count =
              state_payload.contains("nodes") && state_payload.at("nodes").is_array()
                  ? state_payload.at("nodes").size()
                  : static_cast<size_t>(0);
          const auto edge_count =
              state_payload.contains("edges") && state_payload.at("edges").is_array()
                  ? state_payload.at("edges").size()
                  : static_cast<size_t>(0);
          audit_payload["node_count"] = node_count;
          audit_payload["edge_count"] = edge_count;
          deps.append_agent_audit(settings, "agent.state_read", audit_payload);
        }

        try {
          response.payload = util::DumpCanonical(payload);
        } catch (const std::exception &e) {
          return ErrorResponse(500, e.what());
        }
        return response; });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "agent.events.poll")
    {
      static std::atomic<uint64_t> g_agent_sub_seq{0};
      const auto seq = ++g_agent_sub_seq;
      const int64_t cursor = std::max<int64_t>(0, params.value("cursor", 0ll));
      const int limit = params.value("limit", 100);
      const bool has_include_user = params.contains("include_user_events");
      const bool has_include_collab = params.contains("include_collab_events");
      const bool include_user_override = params.value("include_user_events", false);
      const bool include_collab_override = params.value("include_collab_events", false);

      auto future = std::async(std::launch::async, [deps, seq, cursor, limit,
                                                    has_include_user, has_include_collab,
                                                    include_user_override,
                                                    include_collab_override]()
                               {
        const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        const auto config = integrations::ParseAgentAuditConfig(settings);

        integrations::AgentEventReadOptions opts;
        opts.cursor = cursor;
        opts.limit = limit;
        opts.include_agent = true;
        opts.include_user = has_include_user ? include_user_override : config.audit_user_events;
        opts.include_collab = has_include_collab ? include_collab_override
                                                 : config.audit_collab_events;

        std::vector<integrations::AgentAuditEvent> events;
        int64_t next_cursor = cursor;
        std::string err;
        if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err)) {
          return ErrorResponse(500, err.empty() ? "agent.events.poll failed" : err);
        }

        nlohmann::json resp = nlohmann::json::object();
        resp["ok"] = true;
        resp["agent_api_version"] = "v1";
        resp["subscription_id"] = "agent_sub_" + std::to_string(seq);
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
            nlohmann::json{{"query_name", "agent.events.poll"}},
            std::nullopt,
            std::nullopt,
            "qry");
        return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope)); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "agent.action.apply")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      if (!params.contains("action") || !params.at("action").is_object())
      {
        callback->Failure(400, "agent.action.apply: missing action object");
        return true;
      }
      const auto action = params.at("action");
      const auto agent_id = params.value("agent_id", std::string("default-agent"));
      auto future = worker->Post([deps, action, agent_id](aw::store::StoreApi &api)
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
            aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
            aw::engine::contracts::EnvelopeActor{"agent", agent_id},
            nlohmann::json{{"source_method", "agent.action.apply"}},
            response.ok ? std::nullopt : std::optional<int>(response.error_code),
            response.ok ? std::nullopt : std::optional<std::string>(response.error),
            correlation_id,
            std::nullopt,
            agent_id);
        const auto action_envelope = aw::engine::contracts::MakeActionEventEnvelope(
            action,
            response_payload,
            response.ok,
            aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
            aw::engine::contracts::EnvelopeActor{"agent", agent_id},
            nlohmann::json{{"source_method", "agent.action.apply"}},
            response.ok ? std::nullopt : std::optional<int>(response.error_code),
            response.ok ? std::nullopt : std::optional<std::string>(response.error),
            correlation_id,
            command_envelope.message_id,
            agent_id);
        const auto action_envelope_json = aw::engine::contracts::EnvelopeToJson(action_envelope);
        deps.append_world_audit("world.action", "agent_api", action_envelope_json);

        const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        deps.append_agent_audit(settings, "agent.action", action_envelope_json);

        if (response.ok &&
            action.value("type", std::string()) == "node.delete" &&
            response_payload.is_object() &&
            response_payload.contains("deleted_node") &&
            response_payload.at("deleted_node").is_object()) {
          const auto &deleted_node = response_payload.at("deleted_node");
          const auto node_type = deleted_node.value("node_type", std::string());
          const auto deleted_node_id = deleted_node.value("node_id", std::string());
          if (node_type == "pane" && !deleted_node_id.empty()) {
            deps.detach_deleted_pane(deleted_node_id);
          }
        }
        return OkResponse(aw::engine::contracts::EnvelopeToJson(command_envelope)); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "agent.replayActions")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const int64_t from_cursor = std::max<int64_t>(0, params.value("from_cursor", 0ll));
      const int limit = params.value("limit", 500);
      const auto target_workspace_id = params.value("target_workspace_id", std::string());
      auto future = worker->Post([deps, from_cursor, limit, target_workspace_id](aw::store::StoreApi &api)
                                 {
        const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        const auto config = integrations::ParseAgentAuditConfig(settings);

        integrations::AgentEventReadOptions read_opts;
        read_opts.cursor = from_cursor;
        read_opts.limit = limit;
        read_opts.include_agent = true;
        read_opts.include_user = false;
        read_opts.include_collab = false;

        std::vector<integrations::AgentAuditEvent> events;
        int64_t next_cursor = from_cursor;
        std::string err;
        if (!integrations::ReadAuditEvents(config, read_opts, &events, &next_cursor, &err)) {
          return ErrorResponse(500, err.empty() ? "agent.replayActions failed to read log"
                                                : err);
        }

        integrations::ReplayIdMap id_map;
        int applied = 0;
        int failed = 0;
        nlohmann::json failures = nlohmann::json::array();
        for (const auto &event : events) {
          if (!event.entry.is_object()) {
            continue;
          }
          if (!event.entry.contains("kind") || !event.entry.at("kind").is_string()) {
            continue;
          }
          if (event.entry.at("kind").get<std::string>() != "agent.action") {
            continue;
          }
          const auto payload = event.entry.value("payload", nlohmann::json::object());
          if (!payload.is_object() || !payload.contains("payload") ||
              !payload.at("payload").is_object() ||
              !payload.at("payload").contains("action") ||
              !payload.at("payload").at("action").is_object()) {
            continue;
          }

          auto action = payload.at("payload").at("action");
          integrations::RewriteActionIdsForReplay(&action, id_map);
          if (!target_workspace_id.empty() &&
              action.contains("workspace_id") &&
              action.at("workspace_id").is_string()) {
            action["workspace_id"] = target_workspace_id;
          }

          const auto result = deps.apply_world_action(api, action);
          if (!result.ok) {
            failed += 1;
            failures.push_back(nlohmann::json{
                {"seq", event.seq},
                {"error_code", result.error_code},
                {"error", result.error},
            });
            continue;
          }
          applied += 1;

          nlohmann::json replay_result;
          try {
            replay_result = util::ParseJsonStrict(result.payload);
          } catch (...) {
            replay_result = nlohmann::json::object();
          }
          const auto source_result =
              payload.at("payload").value("result", nlohmann::json::object());
          const auto action_type = action.value("type", "");
          if (action_type == "node.create" &&
              source_result.is_object() &&
              source_result.contains("node") &&
              source_result.at("node").is_object() &&
              source_result.at("node").contains("node_id") &&
              source_result.at("node").at("node_id").is_string() &&
              replay_result.contains("node") &&
              replay_result.at("node").is_object() &&
              replay_result.at("node").contains("node_id") &&
              replay_result.at("node").at("node_id").is_string()) {
            id_map.node_ids[source_result.at("node").at("node_id").get<std::string>()] =
                replay_result.at("node").at("node_id").get<std::string>();
          }
          if (action_type == "edge.create" &&
              source_result.is_object() &&
              source_result.contains("edge") &&
              source_result.at("edge").is_object() &&
              source_result.at("edge").contains("edge_id") &&
              source_result.at("edge").at("edge_id").is_string() &&
              replay_result.contains("edge") &&
              replay_result.at("edge").is_object() &&
              replay_result.at("edge").contains("edge_id") &&
              replay_result.at("edge").at("edge_id").is_string()) {
            id_map.edge_ids[source_result.at("edge").at("edge_id").get<std::string>()] =
                replay_result.at("edge").at("edge_id").get<std::string>();
          }
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["agent_api_version"] = "v1";
        resp["from_cursor"] = from_cursor;
        resp["next_cursor"] = next_cursor;
        resp["applied_count"] = applied;
        resp["failed_count"] = failed;
        resp["failures"] = failures;
        resp["target_workspace_id"] =
            target_workspace_id.empty() ? nlohmann::json(nullptr)
                                        : nlohmann::json(target_workspace_id);
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "agent.configureAudit")
    {
      auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
      auto config = integrations::ParseAgentAuditConfig(settings);
      if (params.contains("log_path"))
      {
        if (!params.at("log_path").is_string())
        {
          callback->Failure(400, "agent.configureAudit: log_path must be string");
          return true;
        }
        const auto log_path_text = params.at("log_path").get<std::string>();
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
      if (params.contains("audit_state_reads"))
      {
        if (!params.at("audit_state_reads").is_boolean())
        {
          callback->Failure(400, "agent.configureAudit: audit_state_reads must be boolean");
          return true;
        }
        config.audit_state_reads = params.at("audit_state_reads").get<bool>();
      }
      if (params.contains("audit_user_events"))
      {
        if (!params.at("audit_user_events").is_boolean())
        {
          callback->Failure(400, "agent.configureAudit: audit_user_events must be boolean");
          return true;
        }
        config.audit_user_events = params.at("audit_user_events").get<bool>();
      }
      if (params.contains("audit_collab_events"))
      {
        if (!params.at("audit_collab_events").is_boolean())
        {
          callback->Failure(400, "agent.configureAudit: audit_collab_events must be boolean");
          return true;
        }
        config.audit_collab_events = params.at("audit_collab_events").get<bool>();
      }

      integrations::ApplyAgentAuditConfigToSettings(config, &settings);
      std::string err;
      if (!deps.write_ui_settings || !deps.write_ui_settings(settings, &err))
      {
        callback->Failure(500, err.empty() ? "agent.configureAudit: failed to persist settings"
                                           : err.c_str());
        return true;
      }

      nlohmann::json resp;
      resp["ok"] = true;
      resp["agent_api_version"] = "v1";
      resp["audit_log_path"] = PathToUtf8(config.log_path);
      resp["audit_log_user_managed"] = config.user_managed_path;
      resp["audit_state_reads"] = config.audit_state_reads;
      resp["audit_user_events"] = config.audit_user_events;
      resp["audit_collab_events"] = config.audit_collab_events;
      resp["gc_managed"] = !config.user_managed_path;
      callback->Success(resp.dump());
      return true;
    }

    return false;
  }

} // namespace aw
