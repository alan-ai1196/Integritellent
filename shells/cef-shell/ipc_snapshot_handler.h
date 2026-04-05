#pragma once

#include <functional>
#include <string>

#include "cef-shell/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct SnapshotHandlerDeps
  {
    std::function<nlohmann::json()> load_ui_settings;
    std::function<bool(const nlohmann::json &settings)> is_storage_degraded_mode;
    std::function<void(const std::string &note,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        start_workspace_snapshot;
    std::function<void(const std::string &pane_id,
                       const std::string &note,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        start_pane_snapshot;
    std::function<void(const std::string &note,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        start_freeze_now;
    std::function<void(const std::string &snapshot_id,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        restore_workspace_snapshot;
    std::function<void(const std::string &pane_id,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        list_pane_snapshots;
    std::function<void(const std::string &snapshot_id,
                       const std::string &pane_id,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        restore_pane_snapshot;
    std::function<void(const std::string &snapshot_id,
                       bool pinned,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        pin_snapshot;
    std::function<void(const std::string &snapshot_id,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                       IpcAsyncDeps async_deps)>
        delete_snapshot;
  };

  bool HandleSnapshotQuery(const std::string &method,
                           const nlohmann::json &params,
                           CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                           IpcAsyncDeps async_deps,
                           const SnapshotHandlerDeps &deps);

} // namespace aw
