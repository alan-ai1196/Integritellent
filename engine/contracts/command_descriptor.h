#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  enum class CommandRunMode
  {
    kManual,
    kAuto,
  };

  enum class CommandKind
  {
    kOpenPane,
    kShellAction,
    kInvokeCapability,
  };

  std::string_view CommandRunModeToString(CommandRunMode mode);
  CommandRunMode ParseCommandRunMode(std::string_view raw,
                                     CommandRunMode fallback = CommandRunMode::kManual);
  std::string_view CommandKindToString(CommandKind kind);
  CommandKind ParseCommandKind(std::string_view raw,
                               CommandKind fallback = CommandKind::kOpenPane);

  struct CommandDescriptor
  {
    std::string command_id;
    std::string plugin_id;
    std::string title;
    std::string description;
    std::string category;
    std::string args_schema_ref;
    std::string result_schema_ref;
    CommandRunMode run_mode = CommandRunMode::kManual;
    std::vector<std::string> required_permissions;
    AuditLevel audit_level = AuditLevel::kBasic;
    std::vector<std::string> policy_tags;
    CommandKind command_kind = CommandKind::kOpenPane;
    std::string target_ref;
    std::vector<std::string> side_effect_profile;
    CapabilityStorageProfile storage_profile;
    std::vector<std::string> visibility_rules;
    std::string match_text;
    std::string action = "open_plugin_pane";
    std::string target_url;
    std::optional<std::string> source_manifest_ref;
  };

  bool ValidateCommandDescriptor(const CommandDescriptor &descriptor, std::string *error);
  nlohmann::json CommandDescriptorToJson(const CommandDescriptor &descriptor);

} // namespace aw::engine::contracts
