#pragma once

#include <functional>
#include <memory>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
    class StoreWorker;
  }

  struct AgentAuditHandlerDeps
  {
    std::function<std::shared_ptr<store::StoreWorker>()> get_store_worker;
    std::function<nlohmann::json()> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<IpcResponse(store::StoreApi &api, const std::string &requested_workspace_id)>
        build_world_state_response;
    std::function<IpcResponse(store::StoreApi &api, const nlohmann::json &action)>
        apply_world_action;
    std::function<void(const std::string &kind,
                       const std::string &run_id,
                       const nlohmann::json &payload)>
        append_world_audit;
    std::function<void(const nlohmann::json &settings,
                       const std::string &kind,
                       const nlohmann::json &payload)>
        append_agent_audit;
    std::function<void(const std::string &pane_id)> detach_deleted_pane;
  };

  bool HandleAgentAuditQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             IpcAsyncDeps async_deps,
                             const AgentAuditHandlerDeps &deps);

} // namespace aw
