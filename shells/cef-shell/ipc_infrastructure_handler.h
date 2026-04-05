#pragma once

#include <functional>
#include <string>

#include "cef-shell/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  class MainWindow;

  struct InfrastructureHandlerDeps
  {
    MainWindow *main_window = nullptr;
  };

  bool HandleInfrastructureQuery(const std::string &method,
                                 const nlohmann::json &params,
                                 CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                 IpcAsyncDeps async_deps,
                                 const InfrastructureHandlerDeps &deps);

} // namespace aw
