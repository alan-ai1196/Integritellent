#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::integrations {

struct PluginCommandSpec {
  std::string command_id;
  std::string label;
  std::string match_text;
  std::string action = "open_plugin_pane";
  std::string target_url;
};

struct PluginPaneSpec {
  std::string route;
  std::string title;
};

struct PluginMenuItemSpec {
  std::string item_id;
  std::string label;
  std::string action = "open_plugin_pane";
  std::string target_url;
};

struct PluginSettingFieldSpec {
  std::string value_type;
  nlohmann::json default_value;
};

struct PluginSettingsSchemaSpec {
  int version = 1;
  std::unordered_map<std::string, PluginSettingFieldSpec> properties;
};

struct PluginManifest {
  std::string plugin_id;
  std::string name;
  std::string version;
  std::vector<PluginCommandSpec> commands;
  std::vector<PluginPaneSpec> panes;
  std::vector<PluginMenuItemSpec> context_menu;
  std::vector<PluginMenuItemSpec> toolbar;
  PluginSettingsSchemaSpec settings_schema;
  std::filesystem::path manifest_path;
};

bool LoadPluginManifestFile(const std::filesystem::path& manifest_path,
                            PluginManifest* out,
                            std::string* error);
bool LoadPluginManifests(std::vector<PluginManifest>* out,
                         std::string* error);

nlohmann::json PluginManifestToJson(const PluginManifest& manifest);

bool ValidatePluginSettingValue(const PluginSettingFieldSpec& spec,
                                const nlohmann::json& value);
nlohmann::json BuildPluginDefaultSettings(const PluginManifest& manifest);
nlohmann::json NormalizePluginSettings(const PluginManifest& manifest,
                                       const nlohmann::json& values);

}  // namespace aw::integrations

