#include "cef-shell/ipc_snapshot_handler.h"

#include <optional>
#include <string>

#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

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
      nlohmann::json meta = nlohmann::json{
          {"source_method", command_name},
          {"command_plane", "snapshot-domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          command_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "cmd");
      const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "snapshot"},
          {"kind", "snapshot.command"},
          {"run_id", "snapshot_command_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return util::DumpCanonical(envelope_json);
    }

    std::string BuildSnapshotQueryEnvelopeJson(const std::string &query_name,
                                               nlohmann::json payload,
                                               nlohmann::json context,
                                               nlohmann::json target,
                                               std::optional<std::string> correlation_id,
                                               std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", query_name},
          {"query_plane", "snapshot-domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "query",
          query_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "qry");
      const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "snapshot"},
          {"kind", "snapshot.query"},
          {"run_id", "snapshot_query_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return util::DumpCanonical(envelope_json);
    }

    class CommandEnvelopeCallback final : public CefMessageRouterBrowserSide::Callback
    {
    public:
      CommandEnvelopeCallback(CefRefPtr<CefMessageRouterBrowserSide::Callback> inner,
                              std::string command_name,
                              nlohmann::json context,
                              nlohmann::json target,
                              std::optional<std::string> correlation_id,
                              std::optional<std::string> trace_id)
          : inner_(std::move(inner)),
            command_name_(std::move(command_name)),
            context_(std::move(context)),
            target_(std::move(target)),
            correlation_id_(std::move(correlation_id)),
            trace_id_(std::move(trace_id))
      {
      }

      void Success(const CefString &response) override
      {
        nlohmann::json payload = nlohmann::json::object();
        try
        {
          payload = util::ParseJsonOrThrow(response.ToString());
        }
        catch (...)
        {
          payload = nlohmann::json{{"ok", true}, {"result", response.ToString()}};
        }
        if (!payload.is_object())
        {
          payload = nlohmann::json{{"ok", true}, {"result", payload}};
        }
        if (!payload.contains("ok"))
        {
          payload["ok"] = true;
        }
        inner_->Success(BuildSnapshotCommandEnvelopeJson(
                            command_name_,
                            std::move(payload),
                            context_,
                            target_,
                            correlation_id_,
                            trace_id_)
                            .c_str());
      }

      void Success(const void *data, size_t size) override
      {
        inner_->Success(data, size);
      }

      void Failure(int error_code, const CefString &error_message) override
      {
        inner_->Success(BuildSnapshotCommandEnvelopeJson(
                            command_name_,
                            nlohmann::json{
                                {"ok", false},
                                {"error_code", error_code},
                                {"error", error_message.ToString()},
                            },
                            context_,
                            target_,
                            correlation_id_,
                            trace_id_)
                            .c_str());
      }

    private:
      CefRefPtr<CefMessageRouterBrowserSide::Callback> inner_;
      std::string command_name_;
      nlohmann::json context_;
      nlohmann::json target_;
      std::optional<std::string> correlation_id_;
      std::optional<std::string> trace_id_;

      IMPLEMENT_REFCOUNTING(CommandEnvelopeCallback);
    };

    class QueryEnvelopeCallback final : public CefMessageRouterBrowserSide::Callback
    {
    public:
      QueryEnvelopeCallback(CefRefPtr<CefMessageRouterBrowserSide::Callback> inner,
                            std::string query_name,
                            nlohmann::json context,
                            nlohmann::json target,
                            std::optional<std::string> correlation_id,
                            std::optional<std::string> trace_id)
          : inner_(std::move(inner)),
            query_name_(std::move(query_name)),
            context_(std::move(context)),
            target_(std::move(target)),
            correlation_id_(std::move(correlation_id)),
            trace_id_(std::move(trace_id))
      {
      }

      void Success(const CefString &response) override
      {
        nlohmann::json payload = nlohmann::json::object();
        try
        {
          payload = util::ParseJsonOrThrow(response.ToString());
        }
        catch (...)
        {
          payload = nlohmann::json{{"ok", true}, {"result", response.ToString()}};
        }
        if (!payload.is_object())
        {
          payload = nlohmann::json{{"ok", true}, {"result", payload}};
        }
        if (!payload.contains("ok"))
        {
          payload["ok"] = true;
        }
        inner_->Success(BuildSnapshotQueryEnvelopeJson(
                            query_name_,
                            std::move(payload),
                            context_,
                            target_,
                            correlation_id_,
                            trace_id_)
                            .c_str());
      }

      void Success(const void *data, size_t size) override
      {
        inner_->Success(data, size);
      }

      void Failure(int error_code, const CefString &error_message) override
      {
        inner_->Failure(error_code, error_message);
      }

    private:
      CefRefPtr<CefMessageRouterBrowserSide::Callback> inner_;
      std::string query_name_;
      nlohmann::json context_;
      nlohmann::json target_;
      std::optional<std::string> correlation_id_;
      std::optional<std::string> trace_id_;

      IMPLEMENT_REFCOUNTING(QueryEnvelopeCallback);
    };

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
          new CommandEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
          new QueryEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
          new CommandEnvelopeCallback(
              callback,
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
