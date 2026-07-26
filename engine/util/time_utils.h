#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>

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
} // namespace aw::util
