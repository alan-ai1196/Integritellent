#pragma once

#include <functional>
#include <memory>
#include <string>

#include "app/world_state_service.h"
#include "cef-shell/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
    class StoreWorker;
  }

  struct DesktopGraphHandlerDeps
  {
    std::function<std::shared_ptr<store::StoreWorker>()> get_store_worker;
    std::function<IpcResponse(store::StoreApi &api,
                              const std::string &requested_workspace_id,
                              const WorldStateQueryEnvelopeOptions &envelope_options)>
        build_world_state_response;
    std::function<IpcResponse(store::StoreApi &api, const nlohmann::json &action)>
        apply_world_action;
    std::function<void(const std::string &kind,
                       const std::string &run_id,
                       const nlohmann::json &payload)>
        append_world_audit;
  };

  bool HandleDesktopGraphQuery(const std::string &method,
                               const nlohmann::json &params,
                               CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                               IpcAsyncDeps async_deps,
                               const DesktopGraphHandlerDeps &deps);

} // namespace aw
