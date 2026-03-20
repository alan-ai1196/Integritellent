#pragma once

#include <functional>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct AgentAuditConfigureCommandDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
  };

  IpcResponse BuildAgentAuditConfigureCommandResponse(
      const nlohmann::json &input,
      const nlohmann::json &descriptor_json,
      const AgentAuditConfigureCommandDeps &deps);

} // namespace aw
