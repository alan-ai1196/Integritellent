#pragma once

#include <functional>
#include <optional>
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

  // Request-scoped transport metadata belongs to the envelope, not to the
  // world-state payload. Keeping it separate prevents shells from treating
  // trace data as domain state.
  struct WorldStateQueryEnvelopeOptions
  {
    std::optional<std::string> correlation_id;
    std::optional<std::string> causation_id;
    std::optional<std::string> trace_id;
  };

  IpcResponse BuildWorldStateServiceResponse(store::StoreApi &api,
                                             const std::string &requested_workspace_id,
                                             const WorldStateServiceDeps &deps,
                                             WorldStateQueryEnvelopeOptions envelope_options = {});

  IpcResponse ApplyWorldStateAction(store::StoreApi &api,
                                    const nlohmann::json &action,
                                    const WorldStateServiceDeps &deps);

} // namespace aw
