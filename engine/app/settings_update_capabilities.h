#pragma once

#include <string>

#include "app/capability_handler_deps.h"

namespace aw
{

  bool UpdatePluginSettingsCapability(const nlohmann::json &input,
                                      const CapabilityHandlerDeps &deps,
                                      nlohmann::json *out,
                                      std::string *error);

  bool UpdateUiSettingsCapability(const nlohmann::json &input,
                                  const CapabilityHandlerDeps &deps,
                                  nlohmann::json *out,
                                  std::string *error);

} // namespace aw
