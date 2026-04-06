#include "contracts/command_descriptor.h"

#include <string_view>

namespace aw::engine::contracts
{

  std::string_view CommandRunModeToString(CommandRunMode mode)
  {
    switch (mode)
    {
    case CommandRunMode::kAuto:
      return "auto";
    case CommandRunMode::kManual:
    default:
      return "manual";
    }
  }

  CommandRunMode ParseCommandRunMode(std::string_view raw,
                                     CommandRunMode fallback)
  {
    if (raw == "manual")
    {
      return CommandRunMode::kManual;
    }
    if (raw == "auto")
    {
      return CommandRunMode::kAuto;
    }
    return fallback;
  }

  std::string_view CommandKindToString(CommandKind kind)
  {
    switch (kind)
    {
    case CommandKind::kShellAction:
      return "shell_action";
    case CommandKind::kInvokeCapability:
      return "invoke_capability";
    case CommandKind::kOpenPane:
    default:
      return "open_pane";
    }
  }

  CommandKind ParseCommandKind(std::string_view raw,
                               CommandKind fallback)
  {
    if (raw == "open_pane")
    {
      return CommandKind::kOpenPane;
    }
    if (raw == "shell_action")
    {
      return CommandKind::kShellAction;
    }
    if (raw == "invoke_capability")
    {
      return CommandKind::kInvokeCapability;
    }
    return fallback;
  }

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
        {"run_mode", std::string(CommandRunModeToString(descriptor.run_mode))},
        {"required_permissions", descriptor.required_permissions},
        {"audit_level", std::string(AuditLevelToString(descriptor.audit_level))},
        {"policy_tags", descriptor.policy_tags},
        {"command_kind", std::string(CommandKindToString(descriptor.command_kind))},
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
