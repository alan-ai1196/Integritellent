#pragma once

#include <string>

#include "app/cef/ipc_handler_support.h"

namespace aw
{

  struct AgentEventQueryDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
  };

  IpcResponse BuildAgentEventsQueryResponse(int64_t cursor,
                                            int limit,
                                            bool has_include_user,
                                            bool has_include_collab,
                                            bool include_user_override,
                                            bool include_collab_override,
                                            const AgentEventQueryDeps &deps);

} // namespace aw
