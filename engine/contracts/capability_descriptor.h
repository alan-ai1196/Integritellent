#pragma once

#include <optional>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct CapabilityStorageProfile
  {
    std::vector<std::string> allowed_classes;
    std::string persistence_mode = "none";
    std::vector<std::string> expected_side_effects;
    std::string quota_scope_hint = "app";
    std::string gc_behavior = "none";
  };

  struct CapabilityDescriptor
  {
    std::string capability_id;
    std::string provider_kind;
    std::string provider_id;
    std::string display_name;
    std::string description;
    std::string category;
    std::string version = "1.0";
    std::string input_schema_ref;
    std::string output_schema_ref;
    std::vector<std::string> required_permissions;
    std::string audit_level = "basic";
    std::vector<std::string> policy_tags;
    std::vector<std::string> capability_refs;
    CapabilityStorageProfile storage_profile;
    std::vector<std::string> side_effect_profile;
    std::vector<std::string> execution_modes;
    std::vector<std::string> env_requirements;
    nlohmann::json ui_hints = nlohmann::json::object();
    std::string documentation_ref;
    std::string examples_ref;
    std::optional<std::string> source_manifest_ref;
    std::optional<std::string> source_builtin_metadata_ref;
    std::string deprecation_status = "active";
  };

  bool ValidateCapabilityStorageProfile(const CapabilityStorageProfile &profile,
                                        std::string *error);
  nlohmann::json CapabilityStorageProfileToJson(const CapabilityStorageProfile &profile);
  bool ParseCapabilityStorageProfile(const nlohmann::json &input,
                                     CapabilityStorageProfile *out,
                                     std::string *error);
  bool ParseCapabilityDescriptor(const nlohmann::json &input,
                                 CapabilityDescriptor *out,
                                 std::string *error);
  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error);
  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor);

} // namespace aw::engine::contracts
