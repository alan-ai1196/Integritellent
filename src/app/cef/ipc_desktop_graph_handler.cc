#include "app/cef/ipc_desktop_graph_handler.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include "contracts/envelope.h"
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

    std::optional<std::string> OptString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

    std::string ActionTypeToEventName(const std::string &action_type)
    {
      const auto dot = action_type.rfind('.');
      if (dot == std::string::npos)
      {
        return action_type;
      }
      const auto prefix = action_type.substr(0, dot);
      const auto verb = action_type.substr(dot + 1);
      if (verb == "create")
      {
        return prefix + ".created";
      }
      if (verb == "update")
      {
        return prefix + ".updated";
      }
      if (verb == "delete")
      {
        return prefix + ".deleted";
      }
      return action_type;
    }

    nlohmann::json BuildActionContext(const nlohmann::json &action, const nlohmann::json &result)
    {
      nlohmann::json context = nlohmann::json::object();
      if (const auto workspace_id = OptString(action, "workspace_id"))
      {
        context["workspace_id"] = *workspace_id;
      }
      else if (result.contains("node") && result.at("node").is_object() &&
               result.at("node").contains("workspace_id") &&
               result.at("node").at("workspace_id").is_string())
      {
        context["workspace_id"] = result.at("node").at("workspace_id").get<std::string>();
      }
      else if (result.contains("edge") && result.at("edge").is_object() &&
               result.at("edge").contains("workspace_id") &&
               result.at("edge").at("workspace_id").is_string())
      {
        context["workspace_id"] = result.at("edge").at("workspace_id").get<std::string>();
      }
      return context;
    }

    nlohmann::json BuildActionTarget(const std::string &action_type,
                                     const nlohmann::json &action,
                                     const nlohmann::json &result)
    {
      nlohmann::json target = nlohmann::json::object();
      if (action_type.rfind("node.", 0) == 0)
      {
        target["entity_type"] = "node";
        if (const auto node_id = OptString(action, "node_id"))
        {
          target["entity_id"] = *node_id;
        }
        else if (result.contains("node") && result.at("node").is_object() &&
                 result.at("node").contains("node_id") && result.at("node").at("node_id").is_string())
        {
          target["entity_id"] = result.at("node").at("node_id").get<std::string>();
        }
        else if (result.contains("deleted_node_id") && result.at("deleted_node_id").is_string())
        {
          target["entity_id"] = result.at("deleted_node_id").get<std::string>();
        }
      }
      else if (action_type.rfind("edge.", 0) == 0)
      {
        target["entity_type"] = "edge";
        if (const auto edge_id = OptString(action, "edge_id"))
        {
          target["entity_id"] = *edge_id;
        }
        else if (result.contains("edge") && result.at("edge").is_object() &&
                 result.at("edge").contains("edge_id") && result.at("edge").at("edge_id").is_string())
        {
          target["entity_id"] = result.at("edge").at("edge_id").get<std::string>();
        }
        else if (result.contains("deleted_edge_id") && result.at("deleted_edge_id").is_string())
        {
          target["entity_id"] = result.at("deleted_edge_id").get<std::string>();
        }
      }
      return target;
    }

  } // namespace

  bool HandleDesktopGraphQuery(const std::string &method,
                               const nlohmann::json &params,
                               CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                               IpcAsyncDeps async_deps,
                               const DesktopGraphHandlerDeps &deps)
  {
    if (method == "vnext.getState")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto requested_workspace_id = params.value("workspace_id", "");
      auto future = worker->Post([deps, requested_workspace_id](aw::store::StoreApi &api)
                                 { return deps.build_vnext_state_response(api, requested_workspace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "vnext.subscribeEvents")
    {
      static std::atomic<uint64_t> g_vnext_sub_seq{0};
      const auto seq = ++g_vnext_sub_seq;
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
        opts.include_vnext = true;
        std::vector<integrations::AgentAuditEvent> events;
        int64_t next_cursor = cursor;
        std::string err;
        if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err)) {
          return ErrorResponse(500, err.empty() ? "vnext.subscribeEvents failed" : err);
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["envelope_version"] = aw::engine::contracts::kEnvelopeVersion;
        resp["subscription_id"] = "vnext_sub_" + std::to_string(seq);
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
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "vnext.applyAction")
    {
      auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      if (!params.contains("action") || !params.at("action").is_object())
      {
        callback->Failure(400, "vnext.applyAction: missing action object");
        return true;
      }
      const auto action = params.at("action");
      auto future = worker->Post([deps, action](aw::store::StoreApi &api)
                                 {
        auto response = deps.apply_vnext_action(api, action);
        nlohmann::json response_payload = nlohmann::json::object();
        if (response.ok) {
          try {
            response_payload = util::ParseJsonStrict(response.payload);
          } catch (...) {
            response_payload = nlohmann::json::object();
          }
        }
        std::optional<std::string> correlation_id = OptString(action, "correlation_id");
        if (!correlation_id && response_payload.contains("correlation_id") &&
            response_payload.at("correlation_id").is_string())
        {
          correlation_id = response_payload.at("correlation_id").get<std::string>();
        }
        nlohmann::json envelope_payload = nlohmann::json::object();
        envelope_payload["ok"] = response.ok;
        envelope_payload["action"] = action;
        envelope_payload["result"] = response_payload;
        if (!response.ok)
        {
          envelope_payload["error_code"] = response.error_code;
          envelope_payload["error"] = response.error;
        }
        const auto action_type = action.value("type", std::string("unknown"));
        const auto envelope = aw::engine::contracts::MakeEnvelope(
            "event",
            ActionTypeToEventName(action_type),
            aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            BuildActionContext(action, response_payload),
            BuildActionTarget(action_type, action, response_payload),
            std::move(envelope_payload),
            nlohmann::json{{"source_method", "vnext.applyAction"}},
            correlation_id,
            std::nullopt,
            "evt");
        deps.append_vnext_audit("vnext.action", "vnext_api",
                                aw::engine::contracts::EnvelopeToJson(envelope));
        return response; });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
