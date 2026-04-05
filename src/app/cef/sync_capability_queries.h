#pragma once

#include <optional>
#include <string>

#include "app/ipc_response.h"
#include "app/cef/ipc_capability_handler.h"

namespace aw
{

  struct SyncCapabilityQueryResult
  {
    bool handled = false;
    std::optional<IpcResponse> response = std::nullopt;
  };

  SyncCapabilityQueryResult TryHandleSyncCapabilityQuery(
      const std::string &capability_id,
      const nlohmann::json &params,
      const CapabilityHandlerDeps &deps);

} // namespace aw
