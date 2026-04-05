#pragma once

#include "app/ipc_response.h"
#include "app/cef/ipc_capability_handler.h"

namespace aw
{

  IpcResponse BuildCapabilityRegistryListResponse(const nlohmann::json &params,
                                                  const CapabilityHandlerDeps &deps);
  IpcResponse BuildCapabilityRegistryGetResponse(const std::string &capability_id,
                                                 const nlohmann::json &params,
                                                 const CapabilityHandlerDeps &deps);

} // namespace aw
