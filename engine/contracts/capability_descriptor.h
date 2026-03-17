#pragma once

#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct CapabilityDescriptor
  {
    std::string capability_id;
    std::string provider_id;
    std::string provider_type;
    std::string name;
    std::string description;
    std::string category;
    std::string version = "1.0";
    std::string input_schema_ref;
    std::string output_schema_ref;
    std::vector<std::string> side_effect_profile;
    std::vector<std::string> execution_modes;
    std::vector<std::string> required_permissions;
    std::vector<std::string> env_requirements;
    std::vector<std::string> audit_requirements;
    std::vector<std::string> policy_tags;
    nlohmann::json ui_hints = nlohmann::json::object();
    std::string documentation_ref;
    std::string examples_ref;
    std::string deprecation_status = "active";
  };

  bool ParseCapabilityDescriptor(const nlohmann::json &input,
                                 CapabilityDescriptor *out,
                                 std::string *error);
  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error);
  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor);

} // namespace aw::engine::contracts
