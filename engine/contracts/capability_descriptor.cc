#include "engine/contracts/capability_descriptor.h"

namespace aw::engine::contracts
{
  namespace
  {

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

  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error)
  {
    if (descriptor.capability_id.empty() ||
        descriptor.provider_id.empty() ||
        descriptor.provider_type.empty() ||
        descriptor.name.empty())
    {
      if (error)
      {
        *error = "capability_id, provider_id, provider_type, and name are required";
      }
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
    descriptor.provider_id = input.value("provider_id", std::string());
    descriptor.provider_type = input.value("provider_type", std::string());
    descriptor.name = input.value("name", std::string());
    descriptor.description = input.value("description", std::string());
    descriptor.category = input.value("category", std::string());
    descriptor.version = input.value("version", std::string("1.0"));
    descriptor.input_schema_ref = input.value("input_schema_ref", std::string());
    descriptor.output_schema_ref = input.value("output_schema_ref", std::string());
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
    descriptor.required_permissions = ParseStringArray(input, "required_permissions", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.env_requirements = ParseStringArray(input, "env_requirements", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.audit_requirements = ParseStringArray(input, "audit_requirements", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.policy_tags = ParseStringArray(input, "policy_tags", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.ui_hints = input.value("ui_hints", nlohmann::json::object());
    descriptor.documentation_ref = input.value("documentation_ref", std::string());
    descriptor.examples_ref = input.value("examples_ref", std::string());
    descriptor.deprecation_status = input.value("deprecation_status", std::string("active"));

    if (!ValidateCapabilityDescriptor(descriptor, error))
    {
      return false;
    }

    *out = std::move(descriptor);
    return true;
  }

  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor)
  {
    return nlohmann::json{
        {"capability_id", descriptor.capability_id},
        {"provider_id", descriptor.provider_id},
        {"provider_type", descriptor.provider_type},
        {"name", descriptor.name},
        {"description", descriptor.description},
        {"category", descriptor.category},
        {"version", descriptor.version},
        {"input_schema_ref", descriptor.input_schema_ref},
        {"output_schema_ref", descriptor.output_schema_ref},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"execution_modes", descriptor.execution_modes},
        {"required_permissions", descriptor.required_permissions},
        {"env_requirements", descriptor.env_requirements},
        {"audit_requirements", descriptor.audit_requirements},
        {"policy_tags", descriptor.policy_tags},
        {"ui_hints", descriptor.ui_hints},
        {"documentation_ref", descriptor.documentation_ref},
        {"examples_ref", descriptor.examples_ref},
        {"deprecation_status", descriptor.deprecation_status},
    };
  }

} // namespace aw::engine::contracts
