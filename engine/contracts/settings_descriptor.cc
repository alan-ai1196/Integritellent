#include "contracts/settings_descriptor.h"

namespace aw::engine::contracts
{

  bool ValidateSettingFieldDescriptor(const SettingFieldDescriptor &descriptor,
                                      const nlohmann::json &value)
  {
    const auto &type = descriptor.value_type;
    if (type == "boolean")
    {
      return value.is_boolean();
    }
    if (type == "number")
    {
      return value.is_number();
    }
    if (type == "integer")
    {
      return value.is_number_integer();
    }
    if (type == "object")
    {
      return value.is_object();
    }
    if (type == "array")
    {
      return value.is_array();
    }
    return value.is_string();
  }

  bool ValidateSettingsDescriptor(const SettingsDescriptor &descriptor, std::string *error)
  {
    if (descriptor.settings_id.empty() || descriptor.plugin_id.empty())
    {
      if (error)
      {
        *error = "settings_id and plugin_id are required";
      }
      return false;
    }
    if (!descriptor.defaults.is_object() || !descriptor.ui_hints.is_object())
    {
      if (error)
      {
        *error = "settings defaults and ui_hints must be objects";
      }
      return false;
    }
    if (!ValidateCapabilityStorageProfile(descriptor.storage_profile, error))
    {
      return false;
    }
    return true;
  }

  nlohmann::json SettingsDescriptorToJson(const SettingsDescriptor &descriptor)
  {
    nlohmann::json out = nlohmann::json{
        {"settings_id", descriptor.settings_id},
        {"plugin_id", descriptor.plugin_id},
        {"schema_version", descriptor.schema_version},
        {"defaults", descriptor.defaults},
        {"migration_rules", descriptor.migration_rules},
        {"scopes_supported", descriptor.scopes_supported},
        {"sensitive_fields", descriptor.sensitive_fields},
        {"required_permissions_read", descriptor.required_permissions_read},
        {"required_permissions_write", descriptor.required_permissions_write},
        {"audit_level_read", std::string(AuditLevelToString(descriptor.audit_level_read))},
        {"audit_level_write", std::string(AuditLevelToString(descriptor.audit_level_write))},
        {"storage_profile", CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"export_policy", descriptor.export_policy},
        {"policy_tags", descriptor.policy_tags},
        {"ui_hints", descriptor.ui_hints},
        {"fields", nlohmann::json::object()},
        {"source_manifest_ref", descriptor.source_manifest_ref ? nlohmann::json(*descriptor.source_manifest_ref) : nlohmann::json(nullptr)},
    };
    for (const auto &[key, field] : descriptor.fields)
    {
      out["fields"][key] = nlohmann::json{
          {"type", field.value_type},
          {"default", field.default_value},
          {"ui_hints", field.ui_hints},
      };
    }
    return out;
  }

} // namespace aw::engine::contracts
