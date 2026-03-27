#pragma once

#include <functional>
#include <string>

#include "app/cef/ipc_capability_handler.h"
#include "app/cef/ipc_handler_support.h"
#include "integrations/plugin_runtime.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct PluginRegistryQueryDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<nlohmann::json(nlohmann::json *settings,
                                 const integrations::PluginManifest &manifest,
                                 bool *changed)>
        ensure_plugin_settings_values;
  };

  IpcResponse BuildPluginRegistryDiscoveryResponse(const nlohmann::json &params,
                                                   const PluginRegistryQueryDeps &query_deps,
                                                   const CapabilityHandlerDeps &capability_deps);

} // namespace aw
