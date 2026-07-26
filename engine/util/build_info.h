#pragma once

#include <filesystem>
#include <string>

namespace aw::util
{

    std::string GetAppVersion();
    std::string GetGitCommitShort();
    std::string GetBuildConfig();
    std::string GetBuildTimestampUtc();
    std::string GetCefVersion();

    std::filesystem::path GetWorkspaceRootPath();
    std::filesystem::path GetWorkspaceDbPath();
    std::filesystem::path GetLogsDirPath();

} // namespace aw::util
