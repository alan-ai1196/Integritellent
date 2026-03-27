#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "contracts/plugin_manifest.h"
#include "runtime/capability_registry.h"
#include "runtime/command_registry.h"
#include "runtime/context_action_registry.h"
#include "runtime/settings_registry.h"
#include "nlohmann/json.hpp"

namespace aw::integrations
{

  using CommandDescriptor = engine::contracts::CommandDescriptor;
  using PluginPaneSpec = engine::contracts::PluginPaneSpec;
  using ContextActionDescriptor = engine::contracts::ContextActionDescriptor;
  using SettingFieldDescriptor = engine::contracts::SettingFieldDescriptor;
  using SettingsDescriptor = engine::contracts::SettingsDescriptor;
  using PluginManifest = engine::contracts::PluginManifest;

  bool LoadPluginManifestFile(const std::filesystem::path &manifest_path,
                              PluginManifest *out,
                              std::string *error);
  bool LoadPluginManifests(std::vector<PluginManifest> *out,
                           std::string *error);
  bool LoadPluginRegistrySnapshot(std::vector<PluginManifest> *out,
                                  std::string *error);
  bool LoadCapabilityRegistry(engine::runtime::CapabilityRegistry *out,
                              std::string *error);
  bool LoadCommandRegistry(engine::runtime::CommandRegistry *out,
                           std::string *error);
  bool LoadContextActionRegistry(engine::runtime::ContextActionRegistry *out,
                                 std::string *error);
  bool LoadSettingsRegistry(engine::runtime::SettingsRegistry *out,
                            std::string *error);
  bool ResolvePluginDeclaredPermissions(const std::string &plugin_id,
                                        std::vector<std::string> *out,
                                        std::string *error);
  bool ResolvePluginCommandDescriptor(const std::string &plugin_id,
                                      const std::string &command_id,
                                      CommandDescriptor *out,
                                      std::string *error);
  bool ResolvePluginContextActionDescriptor(const std::string &plugin_id,
                                            const std::string &action_id,
                                            ContextActionDescriptor *out,
                                            std::string *error);
  bool ResolvePluginContextActionInvocation(const std::string &plugin_id,
                                            const std::string &action_id,
                                            const nlohmann::json &input,
                                            nlohmann::json *out,
                                            std::string *error);
  bool ResolvePluginSettingsDescriptor(const std::string &plugin_id,
                                       SettingsDescriptor *out,
                                       std::string *error);
  bool UpdatePluginSettingsFromManifest(
      const std::string &plugin_id,
      const nlohmann::json &values,
      std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings,
      std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings,
      std::function<nlohmann::json(nlohmann::json *settings,
                                   const PluginManifest &manifest,
                                   bool *changed)> ensure_plugin_settings_values,
      nlohmann::json *out,
      std::string *error);
  bool ResolvePluginCommandInvocation(const std::string &plugin_id,
                                      const std::string &command_id,
                                      const nlohmann::json &input,
                                      nlohmann::json *out,
                                      std::string *error);
  bool ResolvePluginCapabilityInvocation(const std::string &capability_id,
                                         const nlohmann::json &input,
                                         nlohmann::json *out,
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

  inline bool ValidatePluginSettingValue(const SettingFieldDescriptor &spec,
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
