#pragma once

#include <string>

#include "app/capability_handler_deps.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{

  bool TryHandleSyncCapabilityQueryInvoke(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const CapabilityHandlerDeps &deps);

} // namespace aw
