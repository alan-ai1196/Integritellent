#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "include/wrapper/cef_message_router.h"
#include "integrations/plugin_runtime.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct SettingsPluginStorageDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<nlohmann::json(const nlohmann::json &settings)> build_storage_governance_json;
    std::function<nlohmann::json(const std::filesystem::path &appdata_dir)> build_storage_usage_json;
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
    std::function<std::string()> get_effective_render_backend_from_command_line;
    std::function<bool()> dx12_runtime_present;
    std::function<std::string()> get_recommended_render_backend;
  };

  bool HandleSettingsPluginStorageQuery(
      const std::string &method,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const SettingsPluginStorageDeps &deps);

} // namespace aw
