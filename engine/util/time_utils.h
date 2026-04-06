#pragma once

#include <ctime>

namespace aw::util
{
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
