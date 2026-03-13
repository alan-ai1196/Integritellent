#pragma once

#include <functional>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct CollabHandlerDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
    std::function<int64_t()> now_unix_ms;
    std::function<std::string()> now_iso_utc;
  };

  bool HandleCollabQuery(const std::string &method,
                         const nlohmann::json &params,
                         CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                         const CollabHandlerDeps &deps);

} // namespace aw
