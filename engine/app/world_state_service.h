#pragma once

#include <functional>
#include <string>

#include "app/ipc_response.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
  }

  struct WorldStateServiceDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
    std::function<int64_t()> now_unix_ms;
  };

  IpcResponse BuildWorldStateServiceResponse(store::StoreApi &api,
                                             const std::string &requested_workspace_id,
                                             const WorldStateServiceDeps &deps);

  IpcResponse ApplyWorldStateAction(store::StoreApi &api,
                                    const nlohmann::json &action,
                                    const WorldStateServiceDeps &deps);

} // namespace aw
