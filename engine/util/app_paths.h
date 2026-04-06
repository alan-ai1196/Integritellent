#pragma once

#include <filesystem>
#include <string>

namespace aw::util
{

    // Returns %APPDATA%/Integritellent/logs/actions.jsonl
    std::filesystem::path GetActionsLogPath(const std::filesystem::path &appdata_root);
    std::filesystem::path GetActionsLogPath();

    // Ensures the actions log exists (creates parent dirs + touches empty file).
    // Returns true if the file exists (or was created).
    bool EnsureActionsLogExists(const std::filesystem::path &actions_log_path,
                                std::string *error);

    // Logs a standard startup path banner (info level).
    void LogStartupPaths();

    // Workbench offline artifacts root: %APPDATA%/Integritellent/workspaces
    std::filesystem::path GetWorkspacesRootPath();
    std::filesystem::path GetWorkspaceRootPath(const std::string &workspace_id);
    std::filesystem::path GetWorkspaceOfflineDir(const std::string &workspace_id);

} // namespace aw::util
