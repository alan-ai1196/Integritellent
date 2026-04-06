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
} // namespace aw::util
