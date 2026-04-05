#pragma once

#include "app/capability_handler_deps.h"
#include "app/ipc_response.h"

namespace aw
{

  IpcResponse BuildCapabilityRegistryListResponse(const nlohmann::json &params,
                                                  const CapabilityHandlerDeps &deps);
  IpcResponse BuildCapabilityRegistryGetResponse(const std::string &capability_id,
                                                 const nlohmann::json &params,
                                                 const CapabilityHandlerDeps &deps);

} // namespace aw
