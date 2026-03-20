#pragma once

#include <functional>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
  }

  struct AgentReplayCommandDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
    std::function<IpcResponse(store::StoreApi &api, const nlohmann::json &action)>
        apply_world_action;
  };

  IpcResponse BuildAgentReplayCommandResponse(store::StoreApi &api,
                                              const nlohmann::json &input,
                                              const nlohmann::json &descriptor_json,
                                              const AgentReplayCommandDeps &deps);

} // namespace aw
