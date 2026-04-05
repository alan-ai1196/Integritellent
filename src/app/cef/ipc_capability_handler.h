#pragma once

#include <string>

#include "app/capability_handler_deps.h"
#include "cef-shell/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{
  bool HandleCapabilityQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             IpcAsyncDeps async_deps,
                             const CapabilityHandlerDeps &deps);

} // namespace aw
