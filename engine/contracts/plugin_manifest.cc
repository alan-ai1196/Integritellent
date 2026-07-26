#include "contracts/plugin_manifest.h"

#include "util/fs.h"

namespace aw::engine::contracts
{

  bool ValidatePluginSettingValue(const SettingFieldDescriptor &spec, const nlohmann::json &value)
  {
    const auto &type = spec.value_type;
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

  nlohmann::json BuildPluginDefaultSettings(const PluginManifest &manifest)
  {
    nlohmann::json out = nlohmann::json::object();
    for (const auto &[key, field] : manifest.settings.fields)
    {
      auto value = manifest.settings.defaults.contains(key)
                       ? manifest.settings.defaults.at(key)
                       : field.default_value;
      if (!ValidatePluginSettingValue(field, value))
      {
        value = field.default_value;
      }
      out[key] = value;
    }
    return out;
  }

  nlohmann::json NormalizePluginSettings(const PluginManifest &manifest,
                                         const nlohmann::json &values)
  {
    nlohmann::json out = nlohmann::json::object();
    const auto input = values.is_object() ? values : nlohmann::json::object();
    const auto defaults = BuildPluginDefaultSettings(manifest);
    for (const auto &[key, field] : manifest.settings.fields)
    {
      if (input.contains(key) && ValidatePluginSettingValue(field, input.at(key)))
      {
        out[key] = input.at(key);
        continue;
      }
      out[key] = defaults.value(key, field.default_value);
    }
    return out;
  }

  bool ValidatePluginManifest(const PluginManifest &manifest, std::string *error)
  {
    if (manifest.manifest_version.empty() ||
        manifest.plugin_id.empty() ||
        manifest.name.empty() ||
        manifest.version.empty() ||
        manifest.display_name.empty())
    {
      if (error)
      {
        *error = "manifest_version, plugin_id, name, version, and display_name are required";
      }
      return false;
    }
    if (!manifest.settings.defaults.is_object() || !manifest.settings.ui_hints.is_object())
    {
      if (error)
      {
        *error = "settings.defaults and settings.ui_hints must be objects";
      }
      return false;
    }
    if (manifest.documentation.overview.empty() || manifest.documentation.agent_usage.empty())
    {
      if (error)
      {
        *error = "documentation.overview and documentation.agent_usage are required";
      }
      return false;
    }
    for (const auto &descriptor : manifest.capabilities)
    {
      if (!ValidateCapabilityDescriptor(descriptor, error))
      {
        return false;
      }
      if (descriptor.provider_kind != ProviderKind::kPlugin || descriptor.provider_id != manifest.plugin_id)
      {
        if (error)
        {
          *error = "plugin capability descriptors must use provider_kind=plugin and provider_id=plugin_id";
        }
        return false;
      }
      if (descriptor.documentation_ref.empty())
      {
        if (error)
        {
          *error = "capability documentation_ref is required";
        }
        return false;
      }
    }
    return true;
  }

  nlohmann::json PluginManifestToJson(const PluginManifest &manifest)
  {
    nlohmann::json out = nlohmann::json::object();
    out["manifest_version"] = manifest.manifest_version;
    out["plugin_id"] = manifest.plugin_id;
    out["name"] = manifest.name;
    out["version"] = manifest.version;
    out["display_name"] = manifest.display_name;
    out["description"] = manifest.description;
    out["author"] = manifest.author;
    out["license"] = manifest.license;
    out["homepage"] = manifest.homepage;
    out["repository"] = manifest.repository;
    out["manifest_path"] = aw::util::PathToUtf8(manifest.manifest_path);
    out["entrypoints"] = nlohmann::json{
        {"commands", manifest.entrypoints.commands},
        {"panes", manifest.entrypoints.panes},
        {"settings", manifest.entrypoints.settings},
        {"capabilities", manifest.entrypoints.capabilities},
        {"context_actions", manifest.entrypoints.context_actions},
    };

    out["commands"] = nlohmann::json::array();
    for (const auto &command : manifest.commands)
    {
      out["commands"].push_back(CommandDescriptorToJson(command));
    }

    out["panes"] = nlohmann::json::array();
    for (const auto &pane : manifest.panes)
    {
      out["panes"].push_back(nlohmann::json{
          {"route", pane.route},
          {"title", pane.title},
          {"description", pane.description},
          {"ui_surface_type", pane.ui_surface_type},
          {"required_permissions", pane.required_permissions},
          {"state_model_ref", pane.state_model_ref},
          {"capability_refs", pane.capability_refs},
          {"supports_minimize", pane.supports_minimize},
          {"supports_snapshot", pane.supports_snapshot},
          {"audit_visibility", pane.audit_visibility},
      });
    }

    out["settings"] = nlohmann::json{
        {"settings_id", manifest.settings.settings_id},
        {"plugin_id", manifest.settings.plugin_id},
        {"schema_version", manifest.settings.schema_version},
        {"defaults", manifest.settings.defaults},
        {"migration_rules", manifest.settings.migration_rules},
        {"scopes_supported", manifest.settings.scopes_supported},
        {"sensitive_fields", manifest.settings.sensitive_fields},
        {"required_permissions_read", manifest.settings.required_permissions_read},
        {"required_permissions_write", manifest.settings.required_permissions_write},
        {"audit_level_read", std::string(AuditLevelToString(manifest.settings.audit_level_read))},
        {"audit_level_write", std::string(AuditLevelToString(manifest.settings.audit_level_write))},
        {"storage_profile", CapabilityStorageProfileToJson(manifest.settings.storage_profile)},
        {"export_policy", manifest.settings.export_policy},
        {"policy_tags", manifest.settings.policy_tags},
        {"ui_hints", manifest.settings.ui_hints},
        {"fields", nlohmann::json::object()},
    };
    for (const auto &[key, field] : manifest.settings.fields)
    {
      out["settings"]["fields"][key] = nlohmann::json{
          {"type", field.value_type},
          {"default", field.default_value},
          {"ui_hints", field.ui_hints},
      };
    }

    out["context_actions"] = nlohmann::json::array();
    for (const auto &action : manifest.context_actions)
    {
      out["context_actions"].push_back(ContextActionDescriptorToJson(action));
    }

    out["capabilities"] = nlohmann::json::array();
    for (const auto &descriptor : manifest.capabilities)
    {
      out["capabilities"].push_back(CapabilityDescriptorToJson(descriptor));
    }

    out["permissions"] = manifest.permissions;
    out["documentation"] = nlohmann::json{
        {"overview", manifest.documentation.overview},
        {"agent_usage", manifest.documentation.agent_usage},
        {"capability_docs", manifest.documentation.capability_docs},
    };
    out["compatibility"] = nlohmann::json{
        {"min_world_kernel_version", manifest.compatibility.min_world_kernel_version},
        {"min_contract_version", manifest.compatibility.min_contract_version},
        {"min_capability_plane_version", manifest.compatibility.min_capability_plane_version},
        {"supported_shells", manifest.compatibility.supported_shells},
    };
    out["dependencies"] = nlohmann::json{
        {"required_plugins", manifest.dependencies.required_plugins},
        {"optional_plugins", manifest.dependencies.optional_plugins},
        {"required_capabilities", manifest.dependencies.required_capabilities},
        {"required_templates", manifest.dependencies.required_templates},
    };
    out["deprecation"] = nlohmann::json{
        {"status", std::string(DeprecationStatusToString(manifest.deprecation.status))},
        {"note", manifest.deprecation.note},
    };
    return out;
  }

} // namespace aw::engine::contracts
