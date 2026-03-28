#pragma once

#include <string>

#include "app/cef/ipc_capability_handler.h"

namespace aw
{

  bool ApplyPluginRegistryPolicyProjection(nlohmann::json *result_payload,
                                           const nlohmann::json &params,
                                           const CapabilityHandlerDeps &deps,
                                           std::string *error);

} // namespace aw
