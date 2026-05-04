#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct ContextActionDescriptor
  {
    std::string action_id;
    std::string plugin_id;
    std::string surface;
    std::string title;
    std::string description;
    std::string when;
    std::string required_context;
    std::vector<std::string> required_permissions;
    AuditLevel audit_level = AuditLevel::kBasic;
    std::vector<std::string> policy_tags;
    std::string command_ref;
    std::string capability_ref;
    std::vector<std::string> side_effect_profile;
    CapabilityStorageProfile storage_profile;
    std::vector<std::string> visibility_rules;
    std::string action = "open_plugin_pane";
    std::string target_ref;
    std::string target_url;
    std::optional<std::string> source_manifest_ref;
  };

  bool ValidateContextActionDescriptor(const ContextActionDescriptor &descriptor,
                                       std::string *error);
  nlohmann::json ContextActionDescriptorToJson(const ContextActionDescriptor &descriptor);

} // namespace aw::engine::contracts
