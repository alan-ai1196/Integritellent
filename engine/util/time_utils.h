#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace aw::util
{
  /// Returns the current Unix timestamp in milliseconds.
  inline int64_t NowUnixMs()
  {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  }

  inline bool UtcTime(std::time_t value, std::tm *out)
  {
    if (!out)
    {
      return false;
    }
#if defined(_WIN32)
    return gmtime_s(out, &value) == 0;
#else
    return gmtime_r(&value, out) != nullptr;
#endif
  }

  inline bool UtcTimeToEpoch(std::tm value, std::time_t *out)
  {
    if (!out)
    {
      return false;
    }
#if defined(_WIN32)
    const std::time_t t = _mkgmtime(&value);
#else
    const std::time_t t = timegm(&value);
#endif
    if (t == static_cast<std::time_t>(-1))
    {
      return false;
    }
    *out = t;
    return true;
  }

  /// Returns the current UTC time formatted as "YYYY-MM-DDTHH:MM:SS.mmmZ".
  inline std::string NowIsoUtc()
  {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto now_t = system_clock::to_time_t(now);
    std::tm tm{};
    UtcTime(now_t, &tm);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    char out[40];
    snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
    return out;
  }
} // namespace aw::util
