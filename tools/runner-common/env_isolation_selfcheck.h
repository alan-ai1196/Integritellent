#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace aw::runner::shared
{

bool RunEnvIsolationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error);

} // namespace aw::runner::shared
