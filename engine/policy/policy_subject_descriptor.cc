#include "policy/policy_subject_descriptor.h"

namespace aw::engine::policy
{

  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::CapabilityDescriptor &descriptor)
  {
    return PolicySubjectDescriptor{
        .subject_kind = "capability",
        .subject_id = descriptor.capability_id,
        .provider_kind = descriptor.provider_kind,
        .provider_id = descriptor.provider_id,
        .required_permissions = descriptor.required_permissions,
        .audit_level = descriptor.audit_level,
        .policy_tags = descriptor.policy_tags,
        .side_effect_profile = descriptor.side_effect_profile,
        .storage_profile = descriptor.storage_profile,
        .target_ref = descriptor.capability_id,
        .visibility_rules = {},
        .resolved_capability_ref = descriptor.capability_id,
        .scope_ref = "",
    };
  }

  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::CommandDescriptor &descriptor)
  {
    return PolicySubjectDescriptor{
        .subject_kind = "command",
        .subject_id = descriptor.command_id,
      .provider_kind = aw::engine::contracts::ProviderKind::kPlugin,
        .provider_id = descriptor.plugin_id,
        .required_permissions = descriptor.required_permissions,
        .audit_level = descriptor.audit_level,
        .policy_tags = descriptor.policy_tags,
        .side_effect_profile = descriptor.side_effect_profile,
        .storage_profile = descriptor.storage_profile,
        .target_ref = descriptor.target_ref,
        .visibility_rules = descriptor.visibility_rules,
        .resolved_capability_ref = descriptor.command_kind == aw::engine::contracts::CommandKind::kInvokeCapability ? descriptor.target_ref : std::string(),
        .scope_ref = "",
    };
  }

  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::ContextActionDescriptor &descriptor)
  {
    return PolicySubjectDescriptor{
        .subject_kind = "context_action",
        .subject_id = descriptor.action_id,
      .provider_kind = aw::engine::contracts::ProviderKind::kPlugin,
        .provider_id = descriptor.plugin_id,
        .required_permissions = descriptor.required_permissions,
        .audit_level = descriptor.audit_level,
        .policy_tags = descriptor.policy_tags,
        .side_effect_profile = descriptor.side_effect_profile,
        .storage_profile = descriptor.storage_profile,
        .target_ref = descriptor.target_ref,
        .visibility_rules = descriptor.visibility_rules,
        .resolved_capability_ref = descriptor.capability_ref,
        .scope_ref = descriptor.surface,
    };
  }

  PolicySubjectDescriptor MakePolicySubjectDescriptor(
      const aw::engine::contracts::SettingsDescriptor &descriptor,
      const std::string &subject_kind,
      const std::string &scope_ref)
  {
    const bool is_write = subject_kind == "settings_write";
    return PolicySubjectDescriptor{
        .subject_kind = subject_kind,
        .subject_id = descriptor.settings_id,
      .provider_kind = aw::engine::contracts::ProviderKind::kPlugin,
        .provider_id = descriptor.plugin_id,
        .required_permissions = is_write ? descriptor.required_permissions_write : descriptor.required_permissions_read,
        .audit_level = is_write ? descriptor.audit_level_write : descriptor.audit_level_read,
        .policy_tags = descriptor.policy_tags,
        .side_effect_profile = is_write ? descriptor.storage_profile.expected_side_effects : std::vector<std::string>{},
        .storage_profile = descriptor.storage_profile,
        .target_ref = descriptor.settings_id,
        .visibility_rules = {},
        .resolved_capability_ref = "",
        .scope_ref = scope_ref,
    };
  }

  nlohmann::json PolicySubjectDescriptorToJson(const PolicySubjectDescriptor &descriptor)
  {
    return nlohmann::json{
        {"subject_kind", descriptor.subject_kind},
        {"subject_id", descriptor.subject_id},
      {"provider_kind", std::string(aw::engine::contracts::ProviderKindToString(descriptor.provider_kind))},
        {"provider_id", descriptor.provider_id},
        {"required_permissions", descriptor.required_permissions},
      {"audit_level", std::string(aw::engine::contracts::AuditLevelToString(descriptor.audit_level))},
        {"policy_tags", descriptor.policy_tags},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"storage_profile", aw::engine::contracts::CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"target_ref", descriptor.target_ref},
        {"visibility_rules", descriptor.visibility_rules},
        {"resolved_capability_ref", descriptor.resolved_capability_ref},
        {"scope_ref", descriptor.scope_ref},
    };
  }

} // namespace aw::engine::policy
