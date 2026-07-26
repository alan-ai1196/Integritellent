#include "cef-shell/ipc_env_handler.h"
#include "cef-shell/ipc_handler_support.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "store/store_worker.h"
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

    IpcResponse BuildEnvCommandEnvelopeResponse(const std::string &command_name,
                                                nlohmann::json payload,
                                                nlohmann::json context,
                                                nlohmann::json target,
                                                std::optional<std::string> correlation_id,
                                                std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", command_name},
          {"command_plane", "domain"},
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
          {"channel", "env"},
          {"kind", "env.command"},
          {"run_id", "env_command_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return OkResponse(envelope_json);
    }

    IpcResponse BuildEnvQueryEnvelopeResponse(const std::string &query_name,
                                              nlohmann::json payload,
                                              nlohmann::json context,
                                              nlohmann::json target,
                                              std::optional<std::string> correlation_id,
                                              std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", query_name},
          {"query_plane", "domain"},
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
      return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
    }

  } // namespace

  bool HandleEnvQuery(const std::string &method,
                      const nlohmann::json &params,
                      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                      EnvAsyncDeps async_deps,
                      const EnvHandlerDeps &deps)
  {
    // The worker check happens inside each matched branch (mirroring
    // ipc_workspace_handler.cc): returning false here would report
    // "404 unknown method" for env.* calls while the store worker is
    // stopped, instead of the 409 every sibling handler returns.
    auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");

    if (method == "env.list")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      auto future = worker->Post([deps, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        std::vector<aw::store::EnvironmentRow> envs;
        std::vector<aw::store::PaneEnvBindingRow> bindings;
        if (!api.ListEnvironments(&envs, &err)) {
          return ErrorResponse(500, err.empty() ? "ListEnvironments failed" : err);
        }
        if (!api.ListPaneEnvironmentBindings(&bindings, &err)) {
          return ErrorResponse(500, err.empty() ? "ListPaneEnvironmentBindings failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["environments"] = nlohmann::json::array();
        std::string default_env_id;
        for (const auto &env : envs) {
          resp["environments"].push_back(deps.environment_to_json(env));
          if (default_env_id.empty() && env.is_default) {
            default_env_id = env.env_id;
          }
        }
        resp["pane_env_bindings"] = nlohmann::json::array();
        for (const auto &binding : bindings) {
          resp["pane_env_bindings"].push_back(deps.pane_env_binding_to_json(binding));
        }
        if (default_env_id.empty() && !envs.empty()) {
          default_env_id = envs.front().env_id;
        }
        resp["default_env_id"] =
            default_env_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(default_env_id);
        return BuildEnvQueryEnvelopeResponse(
            "env.list",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment_registry"}, {"entity_id", "workspace"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.create")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto name = params.value("name", std::string("Environment"));
      const bool set_default = params.value("set_default", false);
      auto future = worker->Post([deps, name, set_default, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        aw::store::EnvironmentRow env;
        if (!api.CreateEnvironment(name, set_default, &env, &err)) {
          return BuildEnvCommandEnvelopeResponse(
              "env.create",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "CreateEnvironment failed" : err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "environment"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
        }
        return BuildEnvCommandEnvelopeResponse(
            "env.create",
            nlohmann::json{{"ok", true}, {"environment", deps.environment_to_json(env)}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment"}, {"entity_id", env.env_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.setDefault")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto env_id = params.value("env_id", "");
      if (env_id.empty())
      {
        const auto response = BuildEnvCommandEnvelopeResponse(
            "env.setDefault",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "env.setDefault: env_id is required"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      auto future = worker->Post([env_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.SetDefaultEnvironment(env_id, &err)) {
          return BuildEnvCommandEnvelopeResponse(
              "env.setDefault",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "SetDefaultEnvironment failed" : err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "environment"}, {"entity_id", env_id}},
              correlation_id,
              trace_id);
        }
        return BuildEnvCommandEnvelopeResponse(
            "env.setDefault",
            nlohmann::json{{"ok", true}, {"env_id", env_id}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment"}, {"entity_id", env_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.delete")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto env_id = params.value("env_id", "");
      if (env_id.empty())
      {
        const auto response = BuildEnvCommandEnvelopeResponse(
            "env.delete",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "env.delete: env_id is required"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      auto future = worker->Post([env_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.DeleteEnvironment(env_id, &err)) {
          return BuildEnvCommandEnvelopeResponse(
              "env.delete",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "DeleteEnvironment failed" : err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "environment"}, {"entity_id", env_id}},
              correlation_id,
              trace_id);
        }
        return BuildEnvCommandEnvelopeResponse(
            "env.delete",
            nlohmann::json{{"ok", true}, {"env_id", env_id}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "environment"}, {"entity_id", env_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.bindPane")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      const auto env_id = params.value("env_id", "");
      if (pane_id.empty() || env_id.empty())
      {
        const auto response = BuildEnvCommandEnvelopeResponse(
            "env.bindPane",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "env.bindPane: pane_id and env_id are required"}},
            nlohmann::json{{"pane_id", pane_id}, {"env_id", env_id}},
            nlohmann::json{{"entity_type", "pane_env_binding"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      auto future = worker->Post([deps, pane_id, env_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        aw::store::PaneEnvBindingRow binding;
        if (!api.BindPaneToEnvironment(pane_id, env_id, &binding, &err)) {
          return BuildEnvCommandEnvelopeResponse(
              "env.bindPane",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "BindPaneToEnvironment failed" : err}},
              nlohmann::json{{"pane_id", pane_id}, {"env_id", env_id}},
              nlohmann::json{{"entity_type", "pane_env_binding"}, {"entity_id", pane_id}},
              correlation_id,
              trace_id);
        }
        return BuildEnvCommandEnvelopeResponse(
            "env.bindPane",
            nlohmann::json{{"ok", true}, {"binding", deps.pane_env_binding_to_json(binding)}},
            nlohmann::json{{"pane_id", pane_id}, {"env_id", env_id}},
            nlohmann::json{{"entity_type", "pane_env_binding"}, {"entity_id", pane_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    return false;
  }

} // namespace aw
