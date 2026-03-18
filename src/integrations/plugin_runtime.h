#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "contracts/plugin_manifest.h"
#include "runtime/capability_registry.h"
#include "nlohmann/json.hpp"

namespace aw::integrations
{

  using PluginCommandSpec = engine::contracts::PluginCommandSpec;
  using PluginPaneSpec = engine::contracts::PluginPaneSpec;
  using PluginContextActionSpec = engine::contracts::PluginContextActionSpec;
  using PluginSettingFieldSpec = engine::contracts::PluginSettingFieldSpec;
  using PluginSettingsSchemaSpec = engine::contracts::PluginSettingsSchemaSpec;
  using PluginManifest = engine::contracts::PluginManifest;

  bool LoadPluginManifestFile(const std::filesystem::path &manifest_path,
                              PluginManifest *out,
                              std::string *error);
  bool LoadPluginManifests(std::vector<PluginManifest> *out,
                           std::string *error);
  bool LoadCapabilityRegistry(engine::runtime::CapabilityRegistry *out,
                              std::string *error);
  bool ResolvePluginCapabilityInvocation(const std::vector<PluginManifest> &manifests,
                                         const std::string &capability_id,
                                         const nlohmann::json &input,
                                         nlohmann::json *out,
                                         std::string *error);

  inline nlohmann::json PluginManifestToJson(const PluginManifest &manifest)
  {
    return engine::contracts::PluginManifestToJson(manifest);
  }

  inline bool ValidatePluginSettingValue(const PluginSettingFieldSpec &spec,
                                         const nlohmann::json &value)
  {
    return engine::contracts::ValidatePluginSettingValue(spec, value);
  }

  inline nlohmann::json BuildPluginDefaultSettings(const PluginManifest &manifest)
  {
    return engine::contracts::BuildPluginDefaultSettings(manifest);
  }

  inline nlohmann::json NormalizePluginSettings(const PluginManifest &manifest,
                                                const nlohmann::json &values)
  {
    return engine::contracts::NormalizePluginSettings(manifest, values);
  }

} // namespace aw::integrations
