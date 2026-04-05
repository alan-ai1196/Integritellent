#pragma once

#include <functional>
#include <string>

#include "app/ipc_response.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
  }

  struct AgentStateQueryDeps
  {
    std::function<IpcResponse(store::StoreApi &api, const std::string &requested_workspace_id)>
        build_world_state_response;
    std::function<nlohmann::json()> load_ui_settings;
    std::function<void(const nlohmann::json &settings,
                       const std::string &kind,
                       const nlohmann::json &payload)>
        append_agent_audit;
  };

  IpcResponse BuildAgentStateQueryResponse(store::StoreApi &api,
                                           const std::string &requested_workspace_id,
                                           bool has_requested_audit_read,
                                           bool requested_audit_read,
                                           const AgentStateQueryDeps &deps);

} // namespace aw
