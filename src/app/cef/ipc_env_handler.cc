#include "app/cef/ipc_env_handler.h"
#include "app/cef/ipc_handler_support.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "store/store_worker.h"

namespace aw
{

  bool HandleEnvQuery(const std::string &method,
                      const nlohmann::json &params,
                      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                      EnvAsyncDeps async_deps,
                      const EnvHandlerDeps &deps)
  {
    auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
    if (!worker)
    {
      return false;
    }

    if (method == "env.list")
    {
      auto future = worker->Post([deps](aw::store::StoreApi &api)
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
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.create")
    {
      const auto name = params.value("name", std::string("Environment"));
      const bool set_default = params.value("set_default", false);
      auto future = worker->Post([deps, name, set_default](aw::store::StoreApi &api)
                                 {
        std::string err;
        aw::store::EnvironmentRow env;
        if (!api.CreateEnvironment(name, set_default, &env, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["environment"] = deps.environment_to_json(env);
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.setDefault")
    {
      const auto env_id = params.value("env_id", "");
      if (env_id.empty())
      {
        callback->Failure(400, "env.setDefault: env_id is required");
        return true;
      }
      auto future = worker->Post([env_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.SetDefaultEnvironment(env_id, &err)) {
          return ErrorResponse(500, err.empty() ? "SetDefaultEnvironment failed" : err);
        }
        return OkResponse(nlohmann::json{{"ok", true}, {"env_id", env_id}}); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.delete")
    {
      const auto env_id = params.value("env_id", "");
      if (env_id.empty())
      {
        callback->Failure(400, "env.delete: env_id is required");
        return true;
      }
      auto future = worker->Post([env_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.DeleteEnvironment(env_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteEnvironment failed" : err);
        }
        return OkResponse(nlohmann::json{{"ok", true}, {"env_id", env_id}}); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    if (method == "env.bindPane")
    {
      const auto pane_id = params.value("pane_id", "");
      const auto env_id = params.value("env_id", "");
      if (pane_id.empty() || env_id.empty())
      {
        callback->Failure(400, "env.bindPane: pane_id and env_id are required");
        return true;
      }
      auto future = worker->Post([deps, pane_id, env_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        aw::store::PaneEnvBindingRow binding;
        if (!api.BindPaneToEnvironment(pane_id, env_id, &binding, &err)) {
          return ErrorResponse(500, err.empty() ? "BindPaneToEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["binding"] = deps.pane_env_binding_to_json(binding);
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future),
                         IpcAsyncDeps{std::move(async_deps.is_query_canceled),
                                      std::move(async_deps.forget_query_cancellation)});
      return true;
    }

    return false;
  }

} // namespace aw
