#pragma once

#include "store/dtos.h"

namespace aw::runtime
{

  class ILogEventSink
  {
  public:
    virtual ~ILogEventSink() = default;

    virtual void OnLogEvent(const store::LogEventIndexRow &row) = 0;
  };

} // namespace aw::runtime
