#pragma once

#include <optional>
#include <string>

#include "app/cef/ipc_capability_handler.h"

namespace aw
{

  struct CollabCapabilityInvokeResult
  {
    bool handled = false;
    bool ok = false;
    nlohmann::json result = nlohmann::json::object();
    std::optional<int> error_code = std::nullopt;
    std::optional<std::string> invoke_error = std::nullopt;
  };

  CollabCapabilityInvokeResult TryHandleCollabCapabilityInvoke(
      const std::string &capability_id,
      const nlohmann::json &input,
      const CapabilityHandlerDeps &deps);

} // namespace aw
