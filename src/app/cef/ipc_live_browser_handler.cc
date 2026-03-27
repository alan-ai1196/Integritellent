#include "app/cef/ipc_live_browser_handler.h"
#include "app/cef/ipc_infrastructure_envelope.h"
#include "app/cef/ipc_handler_support.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app/win/main_window.h"
#include "audit/action_log.h"
#include "bridge/snapshot.h"
#include "contracts/envelope.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/fs.h"
#include "util/json.h"

namespace aw
{
  namespace
  {

    using Clock = std::chrono::steady_clock;

    std::unordered_set<std::string> &DeletedPanes()
    {
      static std::unordered_set<std::string> value;
      return value;
    }

    std::unordered_set<std::string> &DeletedTabs()
    {
      static std::unordered_set<std::string> value;
      return value;
    }

    std::unordered_map<std::string, Clock::time_point> &DetachBlockUntil()
    {
      static std::unordered_map<std::string, Clock::time_point> value;
      return value;
    }

    void CleanupDetachBlocks(Clock::time_point now)
    {
      auto &blocks = DetachBlockUntil();
      for (auto it = blocks.begin(); it != blocks.end();)
      {
        if (it->second <= now)
        {
          it = blocks.erase(it);
        }
        else
        {
          ++it;
        }
      }
    }

    bool IsDetachBlocked(const std::string &pane_id)
    {
      const auto &blocks = DetachBlockUntil();
      const auto it = blocks.find(pane_id);
      return it != blocks.end() && it->second > Clock::now();
    }

    nlohmann::json LivePaneStateToJson(const aw::LivePaneState &state)
    {
      nlohmann::json out;
      out["attached"] = state.attached;
      out["pane_id"] = state.pane_id.empty() ? nullptr : nlohmann::json(state.pane_id);
      out["tab_id"] = state.tab_id.empty() ? nullptr : nlohmann::json(state.tab_id);
      out["url"] = state.url.empty() ? nullptr : nlohmann::json(state.url);
      out["title"] = state.title.empty() ? nullptr : nlohmann::json(state.title);
      out["can_back"] = state.can_back;
      out["can_forward"] = state.can_forward;
      out["loading"] = state.loading;
      out["attached_count"] = state.attached_count;
      out["attach_generation"] = state.attach_generation;
      return out;
    }

    bool ParseLiveBounds(const nlohmann::json &params, CefRect *out, std::string *error)
    {
      const nlohmann::json *source = &params;
      if (params.contains("bounds"))
      {
        if (!params.at("bounds").is_object())
        {
          if (error)
            *error = "bounds must be an object";
          return false;
        }
        source = &params.at("bounds");
      }
      auto read_number = [&](const char *key, bool required) -> std::optional<double>
      {
        if (!source->contains(key))
        {
          return required ? std::optional<double>() : std::optional<double>(0.0);
        }
        const auto &value = source->at(key);
        if (!value.is_number())
        {
          return std::nullopt;
        }
        return value.get<double>();
      };

      const auto x = read_number("x", true);
      const auto y = read_number("y", true);
      auto w = read_number("w", true);
      auto h = read_number("h", true);
      if (!w)
        w = read_number("width", true);
      if (!h)
        h = read_number("height", true);

      if (!x || !y || !w || !h)
      {
        if (error)
          *error = "bounds must include x, y, w, h";
        return false;
      }

      *out = CefRect(static_cast<int>(std::round(*x)),
                     static_cast<int>(std::round(*y)),
                     static_cast<int>(std::round(*w)),
                     static_cast<int>(std::round(*h)));
      return true;
    }

    std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params)
    {
      if (!main_window || !main_window->live_manager())
      {
        return "";
      }
      const auto requested = params.value("pane_id", "");
      if (!requested.empty())
      {
        return requested;
      }
      auto focused = main_window->live_manager()->focused_pane_id();
      if (!focused.empty())
      {
        return focused;
      }
      const auto states = main_window->live_manager()->GetStates();
      if (!states.empty())
      {
        return states.front().pane_id;
      }
      return "";
    }

    CefRefPtr<CefBrowser> GetLiveBrowser(MainWindow *main_window, const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetBrowser(pane_id);
    }

    CefRefPtr<bridge::DevToolsClient> GetLiveDevTools(MainWindow *main_window,
                                                      const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetDevTools(pane_id);
    }

  } // namespace

  bool HandleLiveBrowserQuery(const std::string &method,
                              const nlohmann::json &params,
                              uint64_t ipc_seq,
                              CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                              const LiveBrowserHandlerDeps &deps)
  {
    auto *main_window = deps.main_window;
    CleanupDetachBlocks(Clock::now());
    const auto correlation_id = OptionalStringParam(params, "correlation_id");
    const auto trace_id = OptionalStringParam(params, "trace_id");

    if (method == "openUrl")
    {
      const auto url = params.value("url", "");
      if (url.empty())
      {
        callback->Failure(400, "openUrl: missing params.url");
        return true;
      }
      main_window->LoadUrlInWebPanel(url);
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      return true;
    }

    if (method == "runtime.getLiveState")
    {
      if (!main_window || !main_window->live_manager())
      {
        callback->Failure(500, "runtime.getLiveState: live manager unavailable");
        return true;
      }
      nlohmann::json resp;
      resp["ok"] = true;
      const auto pane_id = params.value("pane_id", "");
      if (!pane_id.empty())
      {
        const auto state = main_window->live_manager()->GetState(pane_id);
        if (!state)
        {
          callback->Failure(404, "runtime.getLiveState: pane not attached");
          return true;
        }
        resp["state"] = LivePaneStateToJson(*state);
      }
      else
      {
        resp["states"] = nlohmann::json::array();
        const auto states = main_window->live_manager()->GetStates();
        for (const auto &state : states)
        {
          resp["states"].push_back(LivePaneStateToJson(state));
        }
      }
      const auto response = BuildInfrastructureQueryEnvelopeResponse(
          "runtime.getLiveState",
          "runtime",
          std::move(resp),
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "live_runtime"},
                         {"entity_id", pane_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(pane_id)}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "live.attach")
    {
      if (!main_window || !main_window->live_manager())
      {
        callback->Failure(500, "live.attach: live manager unavailable");
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      const auto tab_id = params.value("tab_id", "");
      CefRect bounds;
      std::string err;
      if (!ParseLiveBounds(params, &bounds, &err))
      {
        callback->Failure(400, std::string("live.attach: ") + err);
        return true;
      }
      if (!pane_id.empty() && DeletedPanes().count(pane_id))
      {
        callback->Failure(410, "live.attach blocked: pane deleted");
        return true;
      }
      if (!tab_id.empty() && DeletedTabs().count(tab_id))
      {
        callback->Failure(410, "live.attach blocked: tab deleted");
        return true;
      }
      if (!pane_id.empty() && IsDetachBlocked(pane_id))
      {
        callback->Failure(409, "live.attach blocked: recently detached");
        return true;
      }

      auto worker = main_window->store_worker();
      auto future = std::async(std::launch::async,
                               [main_window, worker, pane_id, tab_id, bounds, post_to_ui = deps.post_to_ui]()
                               {
        std::string resolved_env_id = "env_default";
        if (worker && !pane_id.empty()) {
          auto env_future = worker->Post([pane_id](store::StoreApi &api)
                                         {
            std::string err;
            const auto binding = api.GetPaneEnvironmentBinding(pane_id, &err);
            if (binding && !binding->env_id.empty()) {
              return binding->env_id;
            }
            std::vector<store::EnvironmentRow> envs;
            if (api.ListEnvironments(&envs, &err)) {
              for (const auto &env : envs) {
                if (env.is_default) {
                  return env.env_id;
                }
              }
              if (!envs.empty()) {
                return envs.front().env_id;
              }
            }
            return std::string("env_default"); });
          resolved_env_id = env_future.get();
        }

        auto ui_promise = std::make_shared<std::promise<IpcResponse>>();
        auto ui_future = ui_promise->get_future();
        post_to_ui([main_window, ui_promise, pane_id, tab_id, bounds, resolved_env_id]() mutable {
          IpcResponse resp;
          std::string attach_err;
          if (!main_window || !main_window->live_manager()) {
            resp = ErrorResponse(500, "live.attach: live manager unavailable");
          } else if (!main_window->live_manager()->Attach(
                         pane_id, tab_id, resolved_env_id, bounds, &attach_err)) {
            resp = ErrorResponse(500, attach_err.empty() ? "live.attach failed" : attach_err);
          } else {
            nlohmann::json payload;
            payload["ok"] = true;
            const auto state = main_window->live_manager()->GetState(pane_id);
            if (state) {
              payload["state"] = LivePaneStateToJson(*state);
            }
            resp = OkResponse(payload);
          }
          ui_promise->set_value(std::move(resp));
        });
        return ui_future.get();
      });
      StartAsyncResponse(callback, std::move(future), IpcAsyncDeps{});
      spdlog::info("ipc#{} SOURCE live.attach pane_id={} tab_id={}", ipc_seq, pane_id, tab_id);
      return true;
    }

    if (method == "live.setBounds")
    {
      if (!main_window || !main_window->live_manager())
      {
        callback->Failure(500, "live.setBounds: live manager unavailable");
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "live.setBounds: missing pane_id");
        return true;
      }
      CefRect bounds;
      std::string err;
      if (!ParseLiveBounds(params, &bounds, &err))
      {
        callback->Failure(400, std::string("live.setBounds: ") + err);
        return true;
      }
      const bool visible = params.value("visible", true);
      if (!main_window->live_manager()->SetBounds(pane_id, bounds, visible, &err))
      {
        callback->Failure(500, err.empty() ? "live.setBounds failed" : err);
        return true;
      }
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      return true;
    }

    if (method == "live.detach")
    {
      if (!main_window || !main_window->live_manager())
      {
        callback->Failure(500, "live.detach: live manager unavailable");
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "live.detach: missing pane_id");
        return true;
      }
      std::string err;
      DetachBlockUntil()[pane_id] = Clock::now() + std::chrono::seconds(2);
      if (!main_window->live_manager()->Detach(pane_id, &err))
      {
        callback->Failure(500, err.empty() ? "live.detach failed" : err);
        return true;
      }
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      spdlog::info("ipc#{} SOURCE live.detach pane_id={}", ipc_seq, pane_id);
      return true;
    }

    if (method == "live.navigate" || method == "live.back" || method == "live.forward" ||
        method == "live.reload" || method == "live.stop")
    {
      if (!main_window || !main_window->live_manager())
      {
        callback->Failure(500, (method + ": live manager unavailable").c_str());
        return true;
      }
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, (method + ": missing pane_id").c_str());
        return true;
      }
      std::string err;
      bool ok = false;
      if (method == "live.navigate")
      {
        const auto url = params.value("url", "");
        if (url.empty())
        {
          callback->Failure(400, "live.navigate: missing url");
          return true;
        }
        ok = main_window->live_manager()->Navigate(pane_id, url, &err);
      }
      else if (method == "live.back")
      {
        ok = main_window->live_manager()->Back(pane_id, &err);
      }
      else if (method == "live.forward")
      {
        ok = main_window->live_manager()->Forward(pane_id, &err);
      }
      else if (method == "live.reload")
      {
        ok = main_window->live_manager()->Reload(pane_id, &err);
      }
      else
      {
        ok = main_window->live_manager()->Stop(pane_id, &err);
      }
      if (!ok)
      {
        callback->Failure(500, err.empty() ? (method + " failed").c_str() : err.c_str());
        return true;
      }
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      return true;
    }

    if (method == "live.restoreScroll")
    {
      const auto pane_id = params.value("pane_id", "");
      if (pane_id.empty())
      {
        callback->Failure(400, "live.restoreScroll: missing pane_id");
        return true;
      }
      const auto devtools = GetLiveDevTools(main_window, pane_id);
      const auto state =
          main_window && main_window->live_manager() ? main_window->live_manager()->GetState(pane_id)
                                                     : std::nullopt;
      if (!devtools || !state || !state->attached)
      {
        callback->Failure(409, "live.restoreScroll: live pane unavailable");
        return true;
      }
      const bool has_scroll_y = params.contains("scroll_y") && params.at("scroll_y").is_number();
      const bool has_ratio = params.contains("scroll_ratio") && params.at("scroll_ratio").is_number();
      if (!has_scroll_y && !has_ratio)
      {
        callback->Failure(400, "live.restoreScroll: missing scroll_y or scroll_ratio");
        return true;
      }
      const double scroll_y = params.value("scroll_y", 0.0);
      const double scroll_ratio = params.value("scroll_ratio", 0.0);
      const int timeout_ms = params.value("timeout_ms", 3000);

      nlohmann::json p;
      if (has_scroll_y)
      {
        p["expression"] =
            "(() => { const y=" + std::to_string(scroll_y) +
            "; window.scrollTo(0, y); return {y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight}; })()";
      }
      else
      {
        p["expression"] =
            "(() => { const ratio=" + std::to_string(scroll_ratio) +
            "; const h=document.documentElement.scrollHeight; const vh=window.innerHeight || 1; const y=Math.max(0, (h - vh) * ratio); window.scrollTo(0, y); return {y, h, vh}; })()";
      }
      p["returnByValue"] = true;
      p["awaitPromise"] = true;

      auto done = std::make_shared<bool>(false);
      deps.post_delayed_to_ui(timeout_ms, [callback, done]()
                              {
        if (*done) {
          return;
        }
        *done = true;
        callback->Failure(504, "live.restoreScroll timed out"); });

      devtools->Execute(
          "Runtime.evaluate", p,
          [callback, done](bool ok, const nlohmann::json &, const std::string &error)
          {
            if (*done)
            {
              return;
            }
            *done = true;
            if (!ok)
            {
              callback->Failure(500, error.empty() ? "scroll restore failed" : error.c_str());
              return;
            }
            callback->Success(nlohmann::json({{"ok", true}, {"scrolled", true}}).dump());
          });
      return true;
    }

    if (method == "runtime.cacheNow")
    {
      const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
      if (deps.is_storage_degraded_mode && deps.is_storage_degraded_mode(settings))
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cacheNow",
            "runtime",
            nlohmann::json{{"ok", false},
                           {"error_code", 409},
                           {"error", "runtime.cacheNow blocked: storage governance degraded mode"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      auto manager = main_window ? main_window->offline_cache_manager() : nullptr;
      if (!manager)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cacheNow",
            "runtime",
            nlohmann::json{{"ok", false}, {"error_code", 409}, {"error", "runtime.cacheNow: manager unavailable"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      const auto tab_id = params.value("tab_id", "");
      auto pane_id = params.value("pane_id", "");
      if (workspace_id.empty() || tab_id.empty())
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cacheNow",
            "runtime",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "runtime.cacheNow: missing workspace_id/tab_id"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      if (pane_id.empty())
      {
        pane_id = SelectLivePaneId(main_window, params);
      }
      if (pane_id.empty())
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cacheNow",
            "runtime",
            nlohmann::json{{"ok", false}, {"error_code", 409}, {"error", "runtime.cacheNow: pane_id unavailable"}},
            nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      aw::app::OfflineCacheRequest req;
      req.workspace_id = workspace_id;
      req.tab_id = tab_id;
      req.pane_id = pane_id;
      req.url = params.value("url", "");
      req.reason = params.value("reason", "manual");
      req.capture_scroll = params.value("capture_scroll", true);
      req.capture_mhtml = params.value("capture_mhtml", true);
      req.capture_screenshot = params.value("capture_screenshot", true);
      req.max_mhtml_mb = params.value("max_mhtml_mb", 50);
      const auto op_id = manager->Enqueue(req);
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "runtime.cacheNow",
          "runtime",
          nlohmann::json{{"ok", true}, {"op_id", op_id}},
          nlohmann::json{{"workspace_id", workspace_id},
                         {"tab_id", tab_id},
                         {"pane_id", pane_id},
                         {"reason", req.reason}},
          nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", op_id}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "runtime.cancelCache")
    {
      auto manager = main_window ? main_window->offline_cache_manager() : nullptr;
      if (!manager)
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cancelCache",
            "runtime",
            nlohmann::json{{"ok", false}, {"error_code", 409}, {"error", "runtime.cancelCache: manager unavailable"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const auto op_id = params.value("op_id", "");
      if (op_id.empty())
      {
        const auto response = BuildInfrastructureCommandEnvelopeResponse(
            "runtime.cancelCache",
            "runtime",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "runtime.cancelCache: missing op_id"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload.c_str());
        return true;
      }
      const bool canceled = manager->Cancel(op_id);
      const auto response = BuildInfrastructureCommandEnvelopeResponse(
          "runtime.cancelCache",
          "runtime",
          nlohmann::json{{"ok", true}, {"canceled", canceled}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "offline_cache_request"}, {"entity_id", op_id}},
          correlation_id,
          trace_id);
      callback->Success(response.payload.c_str());
      return true;
    }

    if (method == "diagnostics.getSnapshot" || method == "diagnostics.listInteractables")
    {
      const auto pane_id = SelectLivePaneId(main_window, params);
      const auto web = GetLiveBrowser(main_window, pane_id);
      const auto devtools = GetLiveDevTools(main_window, pane_id);
      if (!web || !devtools)
      {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const std::string current_url = web->GetMainFrame()->GetURL().ToString();
      std::string title;
      if (main_window && main_window->live_manager())
      {
        const auto state = main_window->live_manager()->GetState(pane_id);
        if (state)
        {
          title = state->title;
        }
      }

      devtools->Execute(
          "Accessibility.getFullAXTree", nlohmann::json::object(),
          [callback, method, current_url, title, pane_id, correlation_id, trace_id](
              bool ok, const nlohmann::json &payload, const std::string &error)
          {
            if (!ok)
            {
              callback->Failure(500, error.c_str());
              return;
            }

            const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);
            nlohmann::json resp;
            resp["ok"] = true;
            resp["url"] = snapshot.url;
            resp["origin"] = snapshot.origin;
            resp["title"] = snapshot.title;
            resp["ax_tree_hash"] = snapshot.ax_tree_hash;
            if (method == "diagnostics.listInteractables")
            {
              resp["interactables"] = snapshot.interactables;
            }
            else
            {
              resp["snapshot"] = snapshot;
            }
            const auto response = BuildInfrastructureQueryEnvelopeResponse(
                method,
                "diagnostics",
                std::move(resp),
                nlohmann::json{{"pane_id", pane_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(pane_id)}},
                nlohmann::json{{"entity_type", "live_pane"},
                               {"entity_id", pane_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(pane_id)}},
                correlation_id,
                trace_id);
            callback->Success(response.payload.c_str());
          });
      return true;
    }

    return false;
  }

} // namespace aw
