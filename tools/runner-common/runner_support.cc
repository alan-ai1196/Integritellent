#include "runner-common/runner_support.h"

#include <chrono>
#include <ctime>

#if defined(_WIN32)
#include <process.h>
#include <stdlib.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif

#include "util/fs.h"

namespace aw::runner
{
  ScopedSqlite::~ScopedSqlite()
  {
    if (db)
    {
      sqlite3_close(db);
    }
  }

  int64_t NowUnixMs()
  {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  }

  std::string NowIsoUtc()
  {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto now_t = system_clock::to_time_t(now);

    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now_t);
#else
    gmtime_r(&now_t, &tm);
#endif

    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);

    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    char out[48];
    snprintf(out, sizeof(out), "%s-%03lldZ", buf, static_cast<long long>(ms));
    return out;
  }

  uint64_t CurrentProcessIdPortable()
  {
#if defined(_WIN32)
    return static_cast<uint64_t>(::_getpid());
#else
    return static_cast<uint64_t>(::getpid());
#endif
  }

  bool OpenSqlite(const std::filesystem::path &path, int flags, sqlite3 **out,
                  std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "sqlite output is null";
      }
      return false;
    }
    *out = nullptr;
    const int rc = sqlite3_open_v2(path.string().c_str(), out, flags, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
      {
        *error = *out ? sqlite3_errmsg(*out) : sqlite3_errstr(rc);
      }
      if (*out)
      {
        sqlite3_close(*out);
        *out = nullptr;
      }
      return false;
    }
    sqlite3_busy_timeout(*out, 2000);
    return true;
  }

  bool SetAppDataForRun(const std::filesystem::path &run_root)
  {
#if defined(_WIN32)
    return _wputenv_s(L"APPDATA", run_root.wstring().c_str()) == 0;
#else
    return setenv("APPDATA", run_root.string().c_str(), 1) == 0;
#endif
  }

  std::filesystem::path DefaultOutDir()
  {
    return aw::util::GetAppDataDir() / "runs";
  }

  std::filesystem::path MakeRunRoot(const std::filesystem::path &out_dir,
                                    const std::string &tag)
  {
    return out_dir / (tag + "_" + NowIsoUtc() + "_" + std::to_string(CurrentProcessIdPortable()));
  }

} // namespace aw::runner
