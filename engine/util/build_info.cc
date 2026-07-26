#include "util/build_info.h"

#include <string>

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
    return INTEGRITELLENT_CEF_VERSION;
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

} // namespace aw::util
