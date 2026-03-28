#pragma once

#include <functional>
#include <string>

#include "app/cef/ipc_capability_handler.h"
#include "app/cef/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{

  struct AsyncBuiltinCapabilityQueryDeps
  {
    std::function<bool(const std::string &source_method,
                       const aw::engine::contracts::CapabilityDescriptor &descriptor,
                       const nlohmann::json &params,
                       const CapabilityHandlerDeps &deps,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        enforce_policy_decision;
  };

  bool TryHandleAsyncBuiltinCapabilityQuery(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      IpcAsyncDeps async_deps,
      const CapabilityHandlerDeps &deps,
      const AsyncBuiltinCapabilityQueryDeps &query_deps);

} // namespace aw
