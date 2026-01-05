#include "util/app_paths.h"

#include <fstream>
#include <system_error>

#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace aw::util
{
    std::filesystem::path GetActionsLogPath(const std::filesystem::path &appdata_root)
    {
        return appdata_root / "logs" / "actions.jsonl";
    }

    std::filesystem::path GetActionsLogPath()
    {
        return GetActionsLogPath(GetAppDataDir());
    }

    bool EnsureActionsLogExists(const std::filesystem::path &actions_log_path,
                                std::string *error)
    {
        try
        {
            EnsureDir(actions_log_path.parent_path());
        }
        catch (const std::exception &e)
        {
            if (error)
                *error = e.what();
            return false;
        }

        // Touch file (append mode creates if missing).
        std::ofstream out(actions_log_path, std::ios::out | std::ios::app | std::ios::binary);
        if (!out.is_open())
        {
            if (error)
                *error = "failed to create actions log";
            return false;
        }
        return true;
    }

    void LogStartupPaths()
    {
        const auto appdata = GetAppDataDir();
        const auto logs_dir = appdata / "logs";
        const auto workspace_root = appdata / "workspace";
        const auto workspace_db = workspace_root / "integritellent.db";
        const auto workspaces_root = appdata / "workspaces";
        const auto actions_log = GetActionsLogPath(appdata);

        // Index DB is currently the workspace DB.
        spdlog::info("AppData root: {}", appdata.string());
        spdlog::info("Logs dir: {}", logs_dir.string());
        spdlog::info("Workspace root: {}", workspace_root.string());
        spdlog::info("Workspace DB path: {}", workspace_db.string());
        spdlog::info("Workspaces root: {}", workspaces_root.string());
        spdlog::info("Actions log path: {}", actions_log.string());
        spdlog::info("Index DB path: {}", workspace_db.string());
    }

    std::filesystem::path GetWorkspacesRootPath()
    {
        return GetAppDataDir() / "workspaces";
    }

    std::filesystem::path GetWorkspaceRootPath(const std::string &workspace_id)
    {
        return GetWorkspacesRootPath() / util::Utf8ToPath(workspace_id);
    }

    std::filesystem::path GetWorkspaceOfflineDir(const std::string &workspace_id)
    {
        return GetWorkspaceRootPath(workspace_id) / "offline";
    }

} // namespace aw::util
