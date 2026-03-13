#include "app/cef/ipc_desktop_graph_handler.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <future>
#include <string>
#include <vector>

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
        resp["contract_version"] = "vnext-1";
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
        nlohmann::json vnext_payload = nlohmann::json::object();
        vnext_payload["source_method"] = "vnext.applyAction";
        vnext_payload["action"] = action;
        vnext_payload["ok"] = response.ok;
        nlohmann::json response_payload = nlohmann::json::object();
        if (action.contains("correlation_id") && action.at("correlation_id").is_string()) {
          vnext_payload["correlation_id"] = action.at("correlation_id");
        }
        if (response.ok) {
          try {
            response_payload = util::ParseJsonStrict(response.payload);
            vnext_payload["result"] = response_payload;
            if (response_payload.contains("correlation_id") &&
                response_payload.at("correlation_id").is_string()) {
              vnext_payload["correlation_id"] = response_payload.at("correlation_id");
            }
          } catch (...) {
            vnext_payload["result"] = nlohmann::json::object();
          }
        } else {
          vnext_payload["error_code"] = response.error_code;
          vnext_payload["error"] = response.error;
        }
        deps.append_vnext_audit("vnext.action", "vnext_api", vnext_payload);
        return response; });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
