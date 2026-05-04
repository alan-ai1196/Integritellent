#pragma once

#include <string>

#include "app/capability_handler_deps.h"

namespace aw
{

  bool ApplyPluginRegistryPolicyProjection(nlohmann::json *result_payload,
                                           const nlohmann::json &params,
                                           const CapabilityHandlerDeps &deps,
                                           std::string *error);

} // namespace aw
