#include "app/cef/ipc_router.h"

#include <algorithm>
#include <fstream>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <string>
#include <vector>

#include "app/win/main_window.h"
#include "adapters/adapter_runtime.h"
#include "adapters/adapter_store.h"
#include "audit/action_log.h"
#include "bridge/snapshot.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/json.h"

namespace aw {
namespace {

std::string NowIsoUtc() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto now_t = system_clock::to_time_t(now);

  std::tm tm{};
  gmtime_s(&tm, &now_t);

  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

  const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
  char out[40];
  snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
  return out;
}

}  // namespace

IpcRouter::IpcRouter(MainWindow* main_window) : main_window_(main_window) {
  CefMessageRouterConfig config;
  router_ = CefMessageRouterBrowserSide::Create(config);
  router_->AddHandler(this, false);
}

bool IpcRouter::OnQuery(CefRefPtr<CefBrowser> /*browser*/,
                        CefRefPtr<CefFrame> /*frame*/,
                        int64_t /*query_id*/,
                        const CefString& request,
                        bool /*persistent*/,
                        CefRefPtr<Callback> callback) {
  try {
    const auto req = util::ParseJsonOrThrow(request.ToString());
    const auto method = req.value("method", "");
    const auto params = req.value("params", nlohmann::json::object());

    if (method == "ping") {
      nlohmann::json resp{{"ok", true}, {"version", "0.0.0"}, {"method", method}};
      callback->Success(resp.dump());
      return true;
    }

    if (method == "openUrl") {
      const auto url = params.value("url", "");
      if (url.empty()) {
        callback->Failure(400, "openUrl: missing params.url");
        return true;
      }
      main_window_->LoadUrlInWebPanel(url);
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      return true;
    }

    if (method == "getSnapshot" || method == "listInteractables") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const std::string current_url = web->GetMainFrame()->GetURL().ToString();
      const std::string title = main_window_->web_title();

      devtools->Execute(
          "Accessibility.getFullAXTree", nlohmann::json::object(),
          [callback, method, current_url, title](bool ok, const nlohmann::json& payload,
                                                 const std::string& error) {
            if (!ok) {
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
            if (method == "listInteractables") {
              resp["interactables"] = snapshot.interactables;
            } else {
              resp["snapshot"] = snapshot;
            }
            callback->Success(resp.dump());
          });
      return true;
    }

    if (method == "setSafeModeOverride") {
      const bool enabled = params.value("enabled", false);
      main_window_->risk_policy().safe_mode_override = enabled;
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", NowIsoUtc()},
          {"level", "audit"},
          {"kind", "safe_mode_override"},
          {"run_id", "ui"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", {{"enabled", enabled}}}});
      callback->Success(nlohmann::json({{"ok", true}, {"enabled", enabled}}).dump());
      return true;
    }

    if (method == "tailLogs") {
      const int max_lines = params.value("max_lines", 200);
      const auto filter = params.value("filter", "");
      const auto log_path = util::GetAppDataDir() / "logs" / "actions.jsonl";

      std::ifstream in(log_path, std::ios::in | std::ios::binary);
      nlohmann::json items = nlohmann::json::array();
      if (in.is_open()) {
        std::string line;
        std::vector<std::string> lines;
        while (std::getline(in, line)) {
          if (!filter.empty() && line.find(filter) == std::string::npos) {
            continue;
          }
          lines.push_back(line);
        }
        const int start = std::max(0, static_cast<int>(lines.size()) - max_lines);
        for (int i = start; i < static_cast<int>(lines.size()); i++) {
          try {
            items.push_back(util::ParseJsonOrThrow(lines[static_cast<size_t>(i)]));
          } catch (...) {
          }
        }
      }

      callback->Success(nlohmann::json({{"ok", true}, {"items", items}}).dump());
      return true;
    }

    if (method == "runAdapter") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const auto adapter_id = params.value("adapter_id", "demo-site");
      const auto start_url =
          params.value("start_url", web->GetMainFrame()->GetURL().ToString());

      auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");
      auto runtime = std::make_shared<adapters::AdapterRuntime>(
          store, web, devtools, &main_window_->risk_policy());

      runtime->Run(adapter_id, start_url,
                   [callback, store, runtime](const adapters::RunResult& r) {
                     nlohmann::json resp;
                     resp["ok"] = r.ok;
                     resp["error"] = r.error;
                     resp["payload"] = r.payload.is_null() ? nlohmann::json::object() : r.payload;
                     callback->Success(resp.dump());
                   });
      return true;
    }

    if (method == "rebuildAdapter") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const auto adapter_id = params.value("adapter_id", "");
      const auto element_name = params.value("element_name", "");
      const auto chosen_role = params.value("role", "");
      const auto chosen_name = params.value("name", "");
      const auto start_url =
          params.value("start_url", web->GetMainFrame()->GetURL().ToString());

      if (adapter_id.empty() || element_name.empty() || chosen_role.empty() ||
          chosen_name.empty()) {
        callback->Failure(400, "rebuildAdapter: missing adapter_id/element_name/role/name");
        return true;
      }

      auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");

      const std::string current_url = web->GetMainFrame()->GetURL().ToString();
      const std::string title = main_window_->web_title();

      devtools->Execute(
          "Accessibility.getFullAXTree", nlohmann::json::object(),
          [callback, store, web, devtools, current_url, title, adapter_id, element_name,
           chosen_role, chosen_name, start_url, this](bool ok, const nlohmann::json& payload,
                                                     const std::string& error) {
            if (!ok) {
              callback->Failure(500, error.c_str());
              return;
            }

            const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);

            std::string load_err;
            auto spec_opt = store->Load(adapter_id, &load_err);
            if (!spec_opt) {
              callback->Failure(404, ("adapter not found: " + load_err).c_str());
              return;
            }

            auto spec = std::move(*spec_opt);
            spec.match.origin = snapshot.origin;
            spec.fingerprint.method = "ax_tree_hash";
            spec.fingerprint.hash = snapshot.ax_tree_hash;
            spec.fingerprint.parts = adapters::ComputeFingerprintParts(snapshot);

            bool updated = false;
            for (auto& st : spec.states) {
              for (auto& el : st.elements) {
                if (el.name != element_name) continue;
                adapters::Locator ax;
                ax.type = "ax";
                ax.ax = adapters::LocatorAx{.role = chosen_role, .name = chosen_name};
                adapters::Locator text;
                text.type = "text";
                text.text = adapters::LocatorText{.contains = chosen_name};
                el.locators.insert(el.locators.begin(), std::move(text));
                el.locators.insert(el.locators.begin(), std::move(ax));
                updated = true;
              }
            }

            if (!updated) {
              callback->Failure(404, "element not found in adapter");
              return;
            }

            std::string save_err;
            if (!store->Save(spec, &save_err)) {
              callback->Failure(500, ("failed to save adapter: " + save_err).c_str());
              return;
            }

            audit::GlobalActionLog().Append(nlohmann::json{
                {"ts", NowIsoUtc()},
                {"level", "audit"},
                {"kind", "rebuild_apply"},
                {"run_id", "ui"},
                {"origin", snapshot.origin},
                {"url", snapshot.url},
                {"adapter_id", adapter_id},
                {"state_id", ""},
                {"payload",
                 {{"element_name", element_name},
                  {"role", chosen_role},
                  {"name", chosen_name},
                  {"new_fingerprint", snapshot.ax_tree_hash}}}});

            auto runtime = std::make_shared<adapters::AdapterRuntime>(
                store, web, devtools, &main_window_->risk_policy());
            runtime->Run(adapter_id, start_url,
                         [callback, runtime, store](const adapters::RunResult& r) {
                           nlohmann::json resp;
                           resp["ok"] = r.ok;
                           resp["error"] = r.error;
                           resp["payload"] =
                               r.payload.is_null() ? nlohmann::json::object() : r.payload;
                           callback->Success(resp.dump());
                         });
          });
      return true;
    }

    callback->Failure(404, ("unknown method: " + method).c_str());
    return true;
  } catch (const std::exception& e) {
    spdlog::warn("IPC parse/dispatch failed: {}", e.what());
    callback->Failure(400, e.what());
    return true;
  }
}

void IpcRouter::OnQueryCanceled(CefRefPtr<CefBrowser> /*browser*/,
                                CefRefPtr<CefFrame> /*frame*/,
                                int64_t /*query_id*/) {}

}  // namespace aw
