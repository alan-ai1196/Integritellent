#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "contracts/command_descriptor.h"
#include "contracts/context_action_descriptor.h"
#include "contracts/settings_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct PluginPaneSpec
  {
    std::string route;
    std::string title;
    std::string description;
    std::string ui_surface_type = "pane";
    std::vector<std::string> required_permissions;
    std::string state_model_ref;
    std::vector<std::string> capability_refs;
    bool supports_minimize = true;
    bool supports_snapshot = true;
    std::string audit_visibility = "visible";
  };

  struct PluginEntrypoints
  {
    bool commands = false;
    bool panes = false;
    bool settings = false;
    bool capabilities = false;
    bool context_actions = false;
  };

  struct PluginDocumentation
  {
    std::string overview;
    std::string agent_usage;
    std::vector<std::string> capability_docs;
  };

  struct PluginCompatibility
  {
    std::string min_world_kernel_version;
    std::string min_contract_version;
    std::string min_capability_plane_version;
    std::vector<std::string> supported_shells;
  };

  struct PluginDependencies
  {
    std::vector<std::string> required_plugins;
    std::vector<std::string> optional_plugins;
    std::vector<std::string> required_capabilities;
    std::vector<std::string> required_templates;
  };

  struct PluginDeprecation
  {
    DeprecationStatus status = DeprecationStatus::kActive;
    std::string note;
  };

  struct PluginManifest
  {
    std::string manifest_version = "1.0";
    std::string plugin_id;
    std::string name;
    std::string version;
    std::string display_name;
    std::string description;
    std::string author;
    std::string license;
    std::string homepage;
    std::string repository;
    PluginEntrypoints entrypoints;
    std::vector<CommandDescriptor> commands;
    std::vector<PluginPaneSpec> panes;
    SettingsDescriptor settings;
    std::vector<ContextActionDescriptor> context_actions;
    std::vector<CapabilityDescriptor> capabilities;
    std::vector<std::string> permissions;
    PluginDocumentation documentation;
    PluginCompatibility compatibility;
    PluginDependencies dependencies;
    PluginDeprecation deprecation;
    std::filesystem::path manifest_path;
  };

  bool ValidatePluginSettingValue(const SettingFieldDescriptor &spec, const nlohmann::json &value);
  nlohmann::json BuildPluginDefaultSettings(const PluginManifest &manifest);
  nlohmann::json NormalizePluginSettings(const PluginManifest &manifest,
                                         const nlohmann::json &values);
  bool ValidatePluginManifest(const PluginManifest &manifest, std::string *error);
  nlohmann::json PluginManifestToJson(const PluginManifest &manifest);

} // namespace aw::engine::contracts
