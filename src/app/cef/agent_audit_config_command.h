#pragma once

#include <functional>
#include <optional>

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
      const AgentAuditConfigureCommandDeps &deps,
      std::optional<std::string> correlation_id = std::nullopt,
      std::optional<std::string> trace_id = std::nullopt);

} // namespace aw
