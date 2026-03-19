#pragma once

#include <functional>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "integrations/plugin_runtime.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct CapabilityHandlerDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<nlohmann::json(nlohmann::json *settings,
                                 const integrations::PluginManifest &manifest,
                                 bool *changed)>
        ensure_plugin_settings_values;
    std::function<std::optional<integrations::PluginManifest>(
        const std::vector<integrations::PluginManifest> &manifests,
        const std::string &plugin_id)>
        find_plugin_manifest;
    std::function<std::string(std::string)> normalize_render_backend;
    std::function<bool(const std::string &value)> is_valid_render_backend;
    std::function<nlohmann::json(const nlohmann::json &settings)> build_storage_governance_json;
    std::function<int64_t()> now_unix_ms;
  };

  bool HandleCapabilityQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             const CapabilityHandlerDeps &deps);

} // namespace aw
