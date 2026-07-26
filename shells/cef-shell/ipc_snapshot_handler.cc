#include "cef-shell/ipc_snapshot_handler.h"

#include <optional>
#include <string>

#include "cef-shell/ipc_envelope_callback.h"
#include "util/json.h"

namespace aw
{
  namespace
  {

    constexpr IpcEnvelopeSpec kSnapshotCommandSpec{
        "command", "snapshot-domain", "snapshot", "snapshot.command", "snapshot_command_api"};
    constexpr IpcEnvelopeSpec kSnapshotQuerySpec{
        "query", "snapshot-domain", "snapshot", "snapshot.query", "snapshot_query_api"};

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

    std::string BuildSnapshotCommandEnvelopeJson(const std::string &command_name,
                                                 nlohmann::json payload,
                                                 nlohmann::json context,
                                                 nlohmann::json target,
                                                 std::optional<std::string> correlation_id,
                                                 std::optional<std::string> trace_id)
    {
      return BuildIpcEnvelopeJson(kSnapshotCommandSpec,
                                  command_name,
                                  std::move(payload),
                                  std::move(context),
                                  std::move(target),
                                  std::move(correlation_id),
                                  std::move(trace_id));
    }

  } // namespace

  bool HandleSnapshotQuery(const std::string &method,
                           const nlohmann::json &params,
                           CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                           IpcAsyncDeps async_deps,
                           const SnapshotHandlerDeps &deps)
  {
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");

    if (method == "snapshot.workspace.create")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.workspace.create",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 409},
                                  {"error", "snapshot.workspace.create blocked: storage governance degraded mode"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "snapshot_scope"}, {"entity_id", "workspace"}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.start_workspace_snapshot(
          params.value("note", ""),
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.workspace.create",
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "snapshot_scope"}, {"entity_id", "workspace"}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    if (method == "snapshot.pane.create")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.pane.create",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 409},
                                  {"error", "snapshot.pane.create blocked: storage governance degraded mode"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "pane"}, {"entity_id", params.value("pane_id", std::string())}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.pane.create",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 400},
                                  {"error", "snapshot.pane.create: missing pane_id"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "pane"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.start_pane_snapshot(
          pane_id,
          params.value("note", ""),
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.pane.create",
              nlohmann::json{{"pane_id", pane_id}},
              nlohmann::json{{"entity_type", "pane"}, {"entity_id", pane_id}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    if (method == "snapshot.workspace.freeze")
    {
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.workspace.freeze",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 409},
                                  {"error", "snapshot.workspace.freeze blocked: storage governance degraded mode"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "snapshot_scope"}, {"entity_id", "workspace"}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.start_freeze_now(
          params.value("note", ""),
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.workspace.freeze",
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "snapshot_scope"}, {"entity_id", "workspace"}},
              correlation_id,
              trace_id));
      return true;
    }

    if (method == "snapshot.workspace.restore")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.workspace.restore",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 400},
                                  {"error", "snapshot.workspace.restore: missing snapshot_id"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.restore_workspace_snapshot(
          snapshot_id,
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.workspace.restore",
              nlohmann::json{{"snapshot_id", snapshot_id}},
              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", snapshot_id}},
              correlation_id,
              trace_id));
      return true;
    }

    if (method == "snapshot.pane.list")
    {
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "pane.listSnapshots: missing pane_id");
        return true;
      }
      deps.list_pane_snapshots(
          pane_id,
          new IpcEnvelopeCallback(
              callback,
              kSnapshotQuerySpec,
              "snapshot.pane.list",
              nlohmann::json{{"pane_id", pane_id}},
              nlohmann::json{{"entity_type", "pane"}, {"entity_id", pane_id}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    if (method == "snapshot.pane.restore")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.pane.restore",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 400},
                                  {"error", "snapshot.pane.restore: missing snapshot_id"},
                              },
                              nlohmann::json{{"pane_id", params.value("pane_id", std::string())}},
                              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.restore_pane_snapshot(
          snapshot_id,
          params.value("pane_id", ""),
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.pane.restore",
              nlohmann::json{{"snapshot_id", snapshot_id}, {"pane_id", params.value("pane_id", std::string())}},
              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", snapshot_id}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    if (method == "snapshot.workspace.pin")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.workspace.pin",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 400},
                                  {"error", "snapshot.workspace.pin: missing snapshot_id"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.pin_snapshot(
          snapshot_id,
          params.value("pinned", false),
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.workspace.pin",
              nlohmann::json{{"snapshot_id", snapshot_id}, {"pinned", params.value("pinned", false)}},
              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", snapshot_id}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    if (method == "snapshot.workspace.delete")
    {
      const auto snapshot_id = params.value("snapshot_id", "");
      if (snapshot_id.empty())
      {
        callback->Success(BuildSnapshotCommandEnvelopeJson(
                              "snapshot.workspace.delete",
                              nlohmann::json{
                                  {"ok", false},
                                  {"error_code", 400},
                                  {"error", "snapshot.workspace.delete: missing snapshot_id"},
                              },
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
        return true;
      }
      deps.delete_snapshot(
          snapshot_id,
          new IpcEnvelopeCallback(
              callback,
              kSnapshotCommandSpec,
              "snapshot.workspace.delete",
              nlohmann::json{{"snapshot_id", snapshot_id}},
              nlohmann::json{{"entity_type", "snapshot"}, {"entity_id", snapshot_id}},
              correlation_id,
              trace_id),
          std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
