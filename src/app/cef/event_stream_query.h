#pragma once

#include <functional>

#include "app/ipc_response.h"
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
