#pragma once

#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "contracts/command_descriptor.h"
#include "contracts/context_action_descriptor.h"
#include "contracts/settings_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::policy
{

  struct PolicySubjectDescriptor
  {
    std::string subject_kind;
    std::string subject_id;
    std::string provider_kind;
    std::string provider_id;
    std::vector<std::string> required_permissions;
    std::string audit_level = "basic";
    std::vector<std::string> policy_tags;
    std::vector<std::string> side_effect_profile;
    aw::engine::contracts::CapabilityStorageProfile storage_profile;
    std::string target_ref;
    std::vector<std::string> visibility_rules;
    std::string resolved_capability_ref;
    std::string scope_ref;
  };

  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::CapabilityDescriptor &descriptor);
  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::CommandDescriptor &descriptor);
  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::ContextActionDescriptor &descriptor);
  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::SettingsDescriptor &descriptor,
      const std::string &subject_kind,
      const std::string &scope_ref);

  nlohmann::json PolicySubjectDescriptorToJson(const PolicySubjectDescriptor &descriptor);

} // namespace aw::engine::policy
