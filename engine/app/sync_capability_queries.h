#pragma once

#include <optional>
#include <string>

#include "app/capability_handler_deps.h"
#include "app/ipc_response.h"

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
