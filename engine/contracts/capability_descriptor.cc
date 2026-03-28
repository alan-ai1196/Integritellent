#include "contracts/capability_descriptor.h"

namespace aw::engine::contracts
{
  namespace
  {

    bool IsOneOf(const std::string &value, std::initializer_list<const char *> allowed)
    {
      for (const auto *entry : allowed)
      {
        if (value == entry)
        {
          return true;
        }
      }
      return false;
    }

    std::vector<std::string> ParseStringArray(const nlohmann::json &input, const char *key,
                                              std::string *error)
    {
      std::vector<std::string> out;
      if (!input.contains(key))
      {
        return out;
      }
      if (!input.at(key).is_array())
      {
        if (error)
        {
          *error = std::string(key) + " must be an array";
        }
        return {};
      }
      for (const auto &entry : input.at(key))
      {
        if (!entry.is_string())
        {
          if (error)
          {
            *error = std::string(key) + " entries must be strings";
          }
          return {};
        }
        out.push_back(entry.get<std::string>());
      }
      return out;
    }

  } // namespace

  bool ValidateCapabilityStorageProfile(const CapabilityStorageProfile &profile,
                                        std::string *error)
  {
    if (!IsOneOf(profile.persistence_mode, {"none", "ephemeral", "session", "persistent"}))
    {
      if (error)
      {
        *error = "storage_profile.persistence_mode invalid";
      }
      return false;
    }
    if (!IsOneOf(profile.quota_scope_hint, {"app", "workspace", "env", "plugin"}))
    {
      if (error)
      {
        *error = "storage_profile.quota_scope_hint invalid";
      }
      return false;
    }
    if (!IsOneOf(profile.gc_behavior, {"none", "eligible", "protected", "priority"}))
    {
      if (error)
      {
        *error = "storage_profile.gc_behavior invalid";
      }
      return false;
    }
    if (profile.persistence_mode != "none" && profile.allowed_classes.empty())
    {
      if (error)
      {
        *error = "storage_profile.allowed_classes required for non-none persistence_mode";
      }
      return false;
    }
    return true;
  }

  nlohmann::json CapabilityStorageProfileToJson(const CapabilityStorageProfile &profile)
  {
    return nlohmann::json{
        {"allowed_classes", profile.allowed_classes},
        {"persistence_mode", profile.persistence_mode},
        {"expected_side_effects", profile.expected_side_effects},
        {"quota_scope_hint", profile.quota_scope_hint},
        {"gc_behavior", profile.gc_behavior},
    };
  }

  bool ParseCapabilityStorageProfile(const nlohmann::json &input,
                                     CapabilityStorageProfile *out,
                                     std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "storage profile output is null";
      }
      return false;
    }
    *out = CapabilityStorageProfile{};
    if (input.is_null())
    {
      return true;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "storage_profile must be an object";
      }
      return false;
    }
    out->allowed_classes = ParseStringArray(input, "allowed_classes", error);
    if (error && !error->empty())
    {
      return false;
    }
    out->persistence_mode = input.value("persistence_mode", std::string("none"));
    out->expected_side_effects = ParseStringArray(input, "expected_side_effects", error);
    if (error && !error->empty())
    {
      return false;
    }
    out->quota_scope_hint = input.value("quota_scope_hint", std::string("app"));
    out->gc_behavior = input.value("gc_behavior", std::string("none"));
    return ValidateCapabilityStorageProfile(*out, error);
  }

  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error)
  {
    if (descriptor.capability_id.empty() ||
        descriptor.provider_kind.empty() ||
        descriptor.provider_id.empty() ||
        descriptor.display_name.empty())
    {
      if (error)
      {
        *error = "capability_id, provider_kind, provider_id, and display_name are required";
      }
      return false;
    }
    if (!IsOneOf(descriptor.provider_kind, {"builtin", "plugin", "external", "workflow", "agent"}))
    {
      if (error)
      {
        *error = "provider_kind invalid";
      }
      return false;
    }
    if (!IsOneOf(descriptor.audit_level, {"none", "basic", "full", "required"}))
    {
      if (error)
      {
        *error = "audit_level invalid";
      }
      return false;
    }
    if (!ValidateCapabilityStorageProfile(descriptor.storage_profile, error))
    {
      return false;
    }
    if (!descriptor.ui_hints.is_object())
    {
      if (error)
      {
        *error = "ui_hints must be an object";
      }
      return false;
    }
    if (!IsOneOf(descriptor.deprecation_status, {"active", "deprecated", "disabled"}))
    {
      if (error)
      {
        *error = "deprecation_status invalid";
      }
      return false;
    }
    return true;
  }

  bool ParseCapabilityDescriptor(const nlohmann::json &input,
                                 CapabilityDescriptor *out,
                                 std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "output capability descriptor is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "capability descriptor must be an object";
      }
      return false;
    }

    CapabilityDescriptor descriptor;
    descriptor.capability_id = input.value("capability_id", std::string());
    descriptor.provider_kind = input.value("provider_kind", std::string());
    descriptor.provider_id = input.value("provider_id", std::string());
    descriptor.display_name = input.value("display_name", std::string());
    descriptor.description = input.value("description", std::string());
    descriptor.category = input.value("category", std::string());
    descriptor.version = input.value("version", std::string("1.0"));
    descriptor.input_schema_ref = input.value("input_schema_ref", std::string());
    descriptor.output_schema_ref = input.value("output_schema_ref", std::string());
    descriptor.required_permissions = ParseStringArray(input, "required_permissions", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.audit_level = input.value("audit_level", std::string("basic"));
    descriptor.policy_tags = ParseStringArray(input, "policy_tags", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.capability_refs = ParseStringArray(input, "capability_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseCapabilityStorageProfile(
            input.contains("storage_profile") ? input.at("storage_profile") : nlohmann::json::object(),
            &descriptor.storage_profile,
            error))
    {
      return false;
    }
    descriptor.side_effect_profile = ParseStringArray(input, "side_effect_profile", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.execution_modes = ParseStringArray(input, "execution_modes", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.env_requirements = ParseStringArray(input, "env_requirements", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.ui_hints = input.value("ui_hints", nlohmann::json::object());
    descriptor.documentation_ref = input.value("documentation_ref", std::string());
    descriptor.examples_ref = input.value("examples_ref", std::string());
    if (input.contains("source_manifest_ref") && input.at("source_manifest_ref").is_string())
    {
      descriptor.source_manifest_ref = input.at("source_manifest_ref").get<std::string>();
    }
    if (input.contains("source_builtin_metadata_ref") && input.at("source_builtin_metadata_ref").is_string())
    {
      descriptor.source_builtin_metadata_ref = input.at("source_builtin_metadata_ref").get<std::string>();
    }
    descriptor.deprecation_status = input.value("deprecation_status", std::string("active"));

    *out = std::move(descriptor);
    return true;
  }

  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor)
  {
    return nlohmann::json{
        {"capability_id", descriptor.capability_id},
        {"provider_kind", descriptor.provider_kind},
        {"provider_id", descriptor.provider_id},
        {"display_name", descriptor.display_name},
        {"description", descriptor.description},
        {"category", descriptor.category},
        {"version", descriptor.version},
        {"input_schema_ref", descriptor.input_schema_ref},
        {"output_schema_ref", descriptor.output_schema_ref},
        {"required_permissions", descriptor.required_permissions},
        {"audit_level", descriptor.audit_level},
        {"policy_tags", descriptor.policy_tags},
        {"capability_refs", descriptor.capability_refs},
        {"storage_profile", CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"execution_modes", descriptor.execution_modes},
        {"env_requirements", descriptor.env_requirements},
        {"ui_hints", descriptor.ui_hints},
        {"documentation_ref", descriptor.documentation_ref},
        {"examples_ref", descriptor.examples_ref},
        {"source_manifest_ref", descriptor.source_manifest_ref ? nlohmann::json(*descriptor.source_manifest_ref) : nlohmann::json(nullptr)},
        {"source_builtin_metadata_ref", descriptor.source_builtin_metadata_ref ? nlohmann::json(*descriptor.source_builtin_metadata_ref) : nlohmann::json(nullptr)},
        {"deprecation_status", descriptor.deprecation_status},
    };
  }

} // namespace aw::engine::contracts
