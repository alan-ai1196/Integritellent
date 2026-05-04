#include "contracts/context_action_descriptor.h"

namespace aw::engine::contracts
{

  bool ValidateContextActionDescriptor(const ContextActionDescriptor &descriptor,
                                       std::string *error)
  {
    if (descriptor.action_id.empty() ||
        descriptor.plugin_id.empty() ||
        descriptor.surface.empty() ||
        descriptor.title.empty())
    {
      if (error)
      {
        *error = "action_id, plugin_id, surface, and title are required";
      }
      return false;
    }
    if (!ValidateCapabilityStorageProfile(descriptor.storage_profile, error))
    {
      return false;
    }
    return true;
  }

  nlohmann::json ContextActionDescriptorToJson(const ContextActionDescriptor &descriptor)
  {
    return nlohmann::json{
        {"action_id", descriptor.action_id},
        {"plugin_id", descriptor.plugin_id},
        {"surface", descriptor.surface},
        {"title", descriptor.title},
        {"description", descriptor.description},
        {"when", descriptor.when},
        {"required_context", descriptor.required_context},
        {"required_permissions", descriptor.required_permissions},
        {"audit_level", std::string(AuditLevelToString(descriptor.audit_level))},
        {"policy_tags", descriptor.policy_tags},
        {"command_ref", descriptor.command_ref},
        {"capability_ref", descriptor.capability_ref},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"storage_profile", CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"visibility_rules", descriptor.visibility_rules},
        {"action", descriptor.action},
        {"target_ref", descriptor.target_ref},
        {"target_url", descriptor.target_url},
        {"source_manifest_ref", descriptor.source_manifest_ref ? nlohmann::json(*descriptor.source_manifest_ref) : nlohmann::json(nullptr)},
    };
  }

} // namespace aw::engine::contracts
