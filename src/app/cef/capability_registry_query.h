#pragma once

#include "app/cef/ipc_capability_handler.h"
#include "app/cef/ipc_handler_support.h"

namespace aw
{

  IpcResponse BuildCapabilityRegistryListResponse(const nlohmann::json &params,
                                                  const CapabilityHandlerDeps &deps);
  IpcResponse BuildCapabilityRegistryGetResponse(const std::string &capability_id,
                                                 const nlohmann::json &params,
                                                 const CapabilityHandlerDeps &deps);

} // namespace aw
