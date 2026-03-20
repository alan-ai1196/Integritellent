#pragma once

#include "app/cef/ipc_handler_support.h"

namespace aw
{

  IpcResponse BuildWorldEventsQueryResponse(int64_t cursor, int limit);

} // namespace aw
