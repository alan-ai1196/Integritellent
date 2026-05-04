#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct SettingFieldDescriptor
  {
    std::string value_type = "string";
    nlohmann::json default_value = "";
    nlohmann::json ui_hints = nlohmann::json::object();
  };

  struct SettingsDescriptor
  {
    std::string settings_id;
    std::string plugin_id;
    int schema_version = 1;
    std::map<std::string, SettingFieldDescriptor> fields;
    nlohmann::json defaults = nlohmann::json::object();
    std::vector<std::string> migration_rules;
    std::vector<std::string> scopes_supported;
    std::vector<std::string> sensitive_fields;
    std::vector<std::string> required_permissions_read;
    std::vector<std::string> required_permissions_write;
    AuditLevel audit_level_read = AuditLevel::kBasic;
    AuditLevel audit_level_write = AuditLevel::kBasic;
    CapabilityStorageProfile storage_profile;
    std::string export_policy = "manifest_only";
    std::vector<std::string> policy_tags;
    nlohmann::json ui_hints = nlohmann::json::object();
    std::optional<std::string> source_manifest_ref;
  };

  bool ValidateSettingFieldDescriptor(const SettingFieldDescriptor &descriptor,
                                      const nlohmann::json &value);
  bool ValidateSettingsDescriptor(const SettingsDescriptor &descriptor, std::string *error);
  nlohmann::json SettingsDescriptorToJson(const SettingsDescriptor &descriptor);

} // namespace aw::engine::contracts
