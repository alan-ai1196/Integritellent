#include "audit/action_log.h"

#include <fstream>

#include "spdlog/spdlog.h"
#include "util/app_paths.h"
#include "util/fs.h"

namespace aw::audit
{

  ActionLog::ActionLog(std::filesystem::path path) : path_(std::move(path))
  {
    util::EnsureDir(path_.parent_path());
    // Touch the file so readers (LogIndexer) can stat/open it even before any
    // events are appended.
    std::string err;
    if (!util::EnsureActionsLogExists(path_, &err))
    {
      spdlog::warn("ActionLog: failed to ensure actions log exists: {}", err);
    }
  }

  void ActionLog::Append(const nlohmann::json &entry)
  {
    std::scoped_lock lock(mu_);
    std::ofstream out(path_, std::ios::out | std::ios::app | std::ios::binary);
    if (!out.is_open())
    {
      spdlog::warn("ActionLog: failed to open {}", path_.string());
      return;
    }
    out << entry.dump() << "\n";
  }

  ActionLog &GlobalActionLog()
  {
    static ActionLog log(util::GetActionsLogPath());
    return log;
  }

} // namespace aw::audit
