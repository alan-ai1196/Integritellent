#include "contracts/command_descriptor.h"

namespace aw::engine::contracts
{

  bool ValidateCommandDescriptor(const CommandDescriptor &descriptor, std::string *error)
  {
    if (descriptor.command_id.empty() || descriptor.plugin_id.empty() || descriptor.title.empty())
    {
      if (error)
      {
        *error = "command_id, plugin_id, and title are required";
      }
      return false;
    }
    if (!ValidateCapabilityStorageProfile(descriptor.storage_profile, error))
    {
      return false;
    }
    return true;
  }

  nlohmann::json CommandDescriptorToJson(const CommandDescriptor &descriptor)
  {
    return nlohmann::json{
        {"command_id", descriptor.command_id},
        {"plugin_id", descriptor.plugin_id},
        {"title", descriptor.title},
        {"description", descriptor.description},
        {"category", descriptor.category},
        {"args_schema_ref", descriptor.args_schema_ref},
        {"result_schema_ref", descriptor.result_schema_ref},
        {"run_mode", descriptor.run_mode},
        {"required_permissions", descriptor.required_permissions},
        {"audit_level", descriptor.audit_level},
        {"policy_tags", descriptor.policy_tags},
        {"command_kind", descriptor.command_kind},
        {"target_ref", descriptor.target_ref},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"storage_profile", CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"visibility_rules", descriptor.visibility_rules},
        {"match_text", descriptor.match_text},
        {"action", descriptor.action},
        {"target_url", descriptor.target_url},
        {"source_manifest_ref", descriptor.source_manifest_ref ? nlohmann::json(*descriptor.source_manifest_ref) : nlohmann::json(nullptr)},
    };
  }

} // namespace aw::engine::contracts
