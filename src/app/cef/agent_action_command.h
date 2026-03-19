#pragma once

#include <functional>
#include <optional>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "contracts/action_envelope.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
  }

  struct AgentActionCommandDeps
  {
    std::function<IpcResponse(store::StoreApi &api, const nlohmann::json &action)>
        apply_world_action;
    std::function<nlohmann::json()> load_ui_settings;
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

  struct AgentActionCommandResult
  {
    bool ok = false;
    nlohmann::json response_payload = nlohmann::json::object();
    std::optional<int> error_code = std::nullopt;
    std::optional<std::string> error = std::nullopt;
    std::optional<std::string> correlation_id = std::nullopt;
  };

  bool ExecuteAgentActionCommand(store::StoreApi &api,
                                 const nlohmann::json &action,
                                 const std::string &agent_id,
                                 const AgentActionCommandDeps &deps,
                                 AgentActionCommandResult *out,
                                 std::string *error,
                                 std::optional<std::string> forced_correlation_id = std::nullopt);

} // namespace aw
