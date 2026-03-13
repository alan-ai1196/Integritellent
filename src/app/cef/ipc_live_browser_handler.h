#pragma once

#include <functional>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  class MainWindow;

  struct LiveBrowserHandlerDeps
  {
    MainWindow *main_window = nullptr;
    std::function<nlohmann::json()> load_ui_settings;
    std::function<bool(const nlohmann::json &settings)> is_storage_degraded_mode;
    std::function<void(std::function<void()>)> post_to_ui;
    std::function<void(int delay_ms, std::function<void()>)> post_delayed_to_ui;
  };

  bool HandleLiveBrowserQuery(const std::string &method,
                              const nlohmann::json &params,
                              uint64_t ipc_seq,
                              CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                              const LiveBrowserHandlerDeps &deps);

} // namespace aw
