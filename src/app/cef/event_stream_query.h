#pragma once

#include <functional>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct EventStreamQueryDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
  };

  IpcResponse BuildEventStreamQueryResponse(const nlohmann::json &input,
                                            const EventStreamQueryDeps &deps);

} // namespace aw
