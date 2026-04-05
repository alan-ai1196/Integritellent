#pragma once

#include <functional>
#include <memory>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreWorker;
    struct EnvironmentRow;
    struct PaneEnvBindingRow;
  }

  struct EnvHandlerDeps
  {
    std::function<std::shared_ptr<store::StoreWorker>()> get_store_worker;
    std::function<nlohmann::json(const store::EnvironmentRow &row)> environment_to_json;
    std::function<nlohmann::json(const store::PaneEnvBindingRow &row)> pane_env_binding_to_json;
  };

  struct EnvAsyncDeps
  {
    std::function<bool()> is_query_canceled;
    std::function<void()> forget_query_cancellation;
  };

  bool HandleEnvQuery(const std::string &method,
                      const nlohmann::json &params,
                      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                      EnvAsyncDeps async_deps,
                      const EnvHandlerDeps &deps);

} // namespace aw
