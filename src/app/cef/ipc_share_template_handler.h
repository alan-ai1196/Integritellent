#pragma once

#include <functional>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  class MainWindow;

  struct ShareTemplateHandlerDeps
  {
    MainWindow *main_window = nullptr;
    std::function<void(std::function<void()>)> post_to_ui;
  };

  bool HandleShareTemplateQuery(const std::string &method,
                                const nlohmann::json &params,
                                CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                const ShareTemplateHandlerDeps &deps);

} // namespace aw
