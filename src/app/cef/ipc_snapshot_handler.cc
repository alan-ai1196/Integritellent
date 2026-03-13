#include "app/cef/ipc_snapshot_handler.h"

namespace aw
{

  bool HandleSnapshotQuery(const std::string &method,
                           const nlohmann::json &params,
                           CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                           IpcAsyncDeps async_deps,
                           const SnapshotHandlerDeps &deps)
  {
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();

    if (method == "workspace.createSnapshot")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Failure(409, "workspace.createSnapshot blocked: storage governance degraded mode");
        return true;
      }
      deps.start_workspace_snapshot(params.value("note", ""), callback, std::move(async_deps));
      return true;
    }

    if (method == "desktop.createPaneSnapshot")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Failure(409, "pane.createSnapshot blocked: storage governance degraded mode");
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "pane.createSnapshot: missing pane_id");
        return true;
      }
      deps.start_pane_snapshot(pane_id, params.value("note", ""), callback, std::move(async_deps));
      return true;
    }

    if (method == "workspace.freezeNow")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Failure(409, "workspace.freezeNow blocked: storage governance degraded mode");
        return true;
      }
      deps.start_freeze_now(params.value("note", ""), callback);
      return true;
    }

    if (method == "workspace.restoreSnapshot")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Failure(400, "workspace.restoreSnapshot: missing snapshot_id");
        return true;
      }
      deps.restore_workspace_snapshot(snapshot_id, callback);
      return true;
    }

    if (method == "desktop.listPaneSnapshots")
    {
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "pane.listSnapshots: missing pane_id");
        return true;
      }
      deps.list_pane_snapshots(pane_id, callback, std::move(async_deps));
      return true;
    }

    if (method == "desktop.restorePaneSnapshot")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Failure(400, "pane.restoreSnapshot: missing snapshot_id");
        return true;
      }
      deps.restore_pane_snapshot(snapshot_id, params.value("pane_id", ""), callback, std::move(async_deps));
      return true;
    }

    if (method == "workspace.pinSnapshot")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Failure(400, "workspace.pinSnapshot: missing snapshot_id");
        return true;
      }
      deps.pin_snapshot(snapshot_id, params.value("pinned", false), callback, std::move(async_deps));
      return true;
    }

    if (method == "workspace.deleteSnapshot")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Failure(400, "workspace.deleteSnapshot: missing snapshot_id");
        return true;
      }
      deps.delete_snapshot(snapshot_id, callback, std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
