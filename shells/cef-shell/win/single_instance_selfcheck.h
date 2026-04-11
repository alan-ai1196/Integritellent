#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace aw::shells::cef
{

bool RunSingleInstanceSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error);

} // namespace aw::shells::cef
