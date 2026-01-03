#pragma once

#include <filesystem>
#include <string>

namespace aw::store
{
    class StoreDb;
}

namespace aw::util
{

    std::string GetAppVersion();
    std::string GetGitCommitShort();
    std::string GetBuildConfig();
    std::string GetBuildTimestampUtc();
    std::string GetCefVersion();

    int GetDbSchemaVersion(aw::store::StoreDb &db, std::string *error);

    std::filesystem::path GetWorkspaceRootPath();
    std::filesystem::path GetWorkspaceDbPath();
    std::filesystem::path GetLogsDirPath();
    std::filesystem::path GetActionsLogPath();

} // namespace aw::util
