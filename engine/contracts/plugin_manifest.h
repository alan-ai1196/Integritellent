#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct PluginCommandSpec
  {
    std::string command_id;
    std::string title;
    std::string description;
    std::string category;
    std::string args_schema_ref;
    std::string result_schema_ref;
    std::string run_mode = "manual";
    std::vector<std::string> required_permissions;
    std::string audit_level = "basic";
    std::string visibility = "public";
    std::string action = "open_plugin_pane";
    std::string target_url;
    std::string match_text;
  };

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

  struct PluginContextActionSpec
  {
    std::string action_id;
    std::string surface;
    std::string title;
    std::string when;
    std::string required_context;
    std::string command_ref;
    std::string capability_ref;
    std::vector<std::string> required_permissions;
    std::string audit_level = "basic";
    std::string action = "open_plugin_pane";
    std::string target_url;
  };

  struct PluginSettingFieldSpec
  {
    std::string value_type = "string";
    nlohmann::json default_value = "";
    nlohmann::json ui_hints = nlohmann::json::object();
  };

  struct PluginSettingsSchemaSpec
  {
    std::string schema_id;
    int schema_version = 1;
    std::map<std::string, PluginSettingFieldSpec> fields;
    nlohmann::json defaults = nlohmann::json::object();
    std::vector<std::string> migration_rules;
    std::vector<std::string> scope_support;
    std::vector<std::string> sensitive_fields;
    nlohmann::json ui_hints = nlohmann::json::object();
  };

  struct PluginEntrypoints
  {
    bool commands = false;
    bool panes = false;
    bool settings = false;
    bool capabilities = false;
    bool context_actions = false;
  };

  struct PluginAuditProfile
  {
    bool required = true;
    std::string level = "normal";
    std::vector<std::string> required_events;
    std::vector<std::string> redact_fields;
    bool replay_friendly = true;
  };

  struct PluginStorageProfile
  {
    std::vector<std::string> allowed_classes;
    std::string persistence_mode = "none";
    std::vector<std::string> expected_side_effects;
    std::string quota_scope_hint = "app";
    std::string gc_behavior = "none";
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
    std::string status = "active";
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
    std::vector<PluginCommandSpec> commands;
    std::vector<PluginPaneSpec> panes;
    PluginSettingsSchemaSpec settings;
    std::vector<PluginContextActionSpec> context_actions;
    std::vector<CapabilityDescriptor> capabilities;
    std::vector<std::string> permissions;
    PluginAuditProfile audit_profile;
    PluginStorageProfile storage_profile;
    PluginDocumentation documentation;
    PluginCompatibility compatibility;
    PluginDependencies dependencies;
    PluginDeprecation deprecation;
    std::filesystem::path manifest_path;
  };

  bool ValidatePluginSettingValue(const PluginSettingFieldSpec &spec, const nlohmann::json &value);
  nlohmann::json BuildPluginDefaultSettings(const PluginManifest &manifest);
  nlohmann::json NormalizePluginSettings(const PluginManifest &manifest,
                                         const nlohmann::json &values);
  bool ValidatePluginManifest(const PluginManifest &manifest, std::string *error);
  nlohmann::json PluginManifestToJson(const PluginManifest &manifest);

} // namespace aw::engine::contracts
