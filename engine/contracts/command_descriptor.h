#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct CommandDescriptor
  {
    std::string command_id;
    std::string plugin_id;
    std::string title;
    std::string description;
    std::string category;
    std::string args_schema_ref;
    std::string result_schema_ref;
    std::string run_mode = "manual";
    std::vector<std::string> required_permissions;
    std::string audit_level = "basic";
    std::vector<std::string> policy_tags;
    std::string command_kind = "open_pane";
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
