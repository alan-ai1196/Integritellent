#include "util/build_info.h"

#include <string>

#include "include/cef_version.h"
#include "sqlite3.h"
#include "store/store_db.h"
#include "util/build_info_generated.h"
#include "util/fs.h"

namespace aw::util
{

  std::string GetAppVersion()
  {
    return INTEGRITELLENT_VERSION_STR;
  }

  std::string GetGitCommitShort()
  {
    return INTEGRITELLENT_GIT_SHA_SHORT;
  }

  std::string GetBuildConfig()
  {
    return INTEGRITELLENT_BUILD_CONFIG;
  }

  std::string GetBuildTimestampUtc()
  {
    return INTEGRITELLENT_BUILD_TIMESTAMP_UTC;
  }

  std::string GetCefVersion()
  {
#ifdef CEF_VERSION
    return CEF_VERSION;
#else
    return "unknown";
#endif
  }

  int GetDbSchemaVersion(aw::store::StoreDb &db, std::string *error)
  {
    sqlite3 *handle = db.db();
    if (!handle)
    {
      if (error)
      {
        *error = "db is not open";
      }
      return 0;
    }

    const char *sql = "SELECT MAX(version) FROM schema_version";
    sqlite3_stmt *stmt = nullptr;
    const int rc = sqlite3_prepare_v2(handle, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
      {
        *error = sqlite3_errmsg(handle);
      }
      return 0;
    }

    int version = 0;
    const int step = sqlite3_step(stmt);
    if (step == SQLITE_ROW)
    {
      if (sqlite3_column_type(stmt, 0) != SQLITE_NULL)
      {
        version = sqlite3_column_int(stmt, 0);
      }
    }
    else if (step != SQLITE_DONE)
    {
      if (error)
      {
        *error = sqlite3_errmsg(handle);
      }
    }
    sqlite3_finalize(stmt);
    return version;
  }

  std::filesystem::path GetWorkspaceRootPath()
  {
    return GetAppDataDir() / "workspace";
  }

  std::filesystem::path GetWorkspaceDbPath()
  {
    return aw::store::GetDefaultWorkspaceDbPath();
  }

  std::filesystem::path GetLogsDirPath()
  {
    return GetAppDataDir() / "logs";
  }

  std::filesystem::path GetActionsLogPath()
  {
    return GetLogsDirPath() / "actions.jsonl";
  }

} // namespace aw::util
