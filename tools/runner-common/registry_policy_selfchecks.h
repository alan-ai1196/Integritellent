#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace aw::runner::shared
{

bool RunPluginSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                        std::string *report,
                        std::string *error);

bool RunCapabilityRegistrySelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                    std::string *report,
                                    std::string *error);

bool RunPolicyDecisionSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error);

} // namespace aw::runner::shared
