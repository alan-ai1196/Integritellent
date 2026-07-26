#include "cef-shell/snapshotter.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "cef-shell/win/main_window.h"
#include "cef-shell/workspace_layout.h"
#include "integrations/workspace_snapshot.h"
#include "shell_api/browser_surface.h"
#include "shell_api/devtools_host.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/json_canon.h"

namespace aw::integrations {
namespace {

void PostDelayedToUi(const std::shared_ptr<shell_api::ITaskRunner>& task_runner,
                     int delay_ms,
                     std::function<void()> fn) {
  if (task_runner) {
    task_runner->PostDelayed(std::chrono::milliseconds(delay_ms), std::move(fn));
  }
}

int64_t NowUnixMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

bool IsHttpUrl(const std::string& url) {
  std::string lower = url;
  for (auto& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
}

int ReasonPriority(const std::string& reason) {
  if (reason == "rebuild_apply") return 5;
  if (reason == "rebuild_enter") return 4;
  if (reason == "run_fail") return 3;
  if (reason == "run_success") return 2;
  if (reason == "run_start") return 1;
  return 0;
}

std::optional<std::string> MapEventTypeToReason(const std::string& event_type) {
  if (event_type == "run_start") {
    return "run_start";
  }
  if (event_type == "run_success") {
    return "run_success";
  }
  if (event_type == "run_fail") {
    return "run_fail";
  }
  if (event_type == "rebuild_enter") {
    return "rebuild_enter";
  }
  if (event_type == "rebuild_apply") {
    return "rebuild_apply";
  }
  return std::nullopt;
}

std::string BuildEventKey(const store::LogEventIndexRow& row) {
  if (!row.event_id.empty()) {
    return row.event_id;
  }
  if (!row.source.empty() && !row.file_path.empty()) {
    return row.source + ":" + row.file_path + ":" + std::to_string(row.file_offset);
  }
  return std::to_string(row.ts_ms) + ":" + row.event_type;
}

std::string BuildIdemKey(const std::string& workspace_id,
                         const std::string& event_key,
                         const std::string& reason) {
  return workspace_id + ":" + event_key + ":" + reason;
}

struct AutoSnapshotCaptureContext : public std::enable_shared_from_this<AutoSnapshotCaptureContext> {
  std::shared_ptr<store::StoreWorker> worker;
  std::shared_ptr<shell_api::ITaskRunner> task_runner;
  MainWindow* main_window = nullptr;
  Snapshotter::PendingEvent event;
  std::string idem_key;

  int total_budget_ms = 800;
  int per_panel_budget_ms = 150;
  bool finished = false;
  bool panel_pending = false;

  // Invoked exactly once when the capture completes (or is abandoned); the
  // owning Snapshotter uses it to drop its strong reference to this context.
  std::function<void()> on_finished;

  nlohmann::json payload = nlohmann::json::object();
  nlohmann::json web_state = nlohmann::json::object();

  void Start() {
    if (!main_window || !worker || !task_runner) {
      if (on_finished) {
        on_finished();
      }
      return;
    }
    payload["snapshot_version"] = "0.1";
    payload["created_at_ms"] = NowUnixMs();
    payload["kind"] = "auto";
    payload["reason"] = event.reason;
    payload["workspace_id"] = kWorkspaceRootBlockId;
    payload["layout"] = BuildWorkspaceLayoutState(*main_window);

    web_state["block_id"] = kWorkspaceWebPanelId;
    std::string pane_id;
    std::shared_ptr<shell_api::IBrowserSurface> web;
    std::shared_ptr<shell_api::IDevtoolsHost> devtools;
    if (main_window) {
      if (auto* live_manager = main_window->live_manager()) {
        pane_id = live_manager->focused_pane_id();
        if (pane_id.empty()) {
          for (const auto& state : live_manager->GetStates()) {
            if (state.attached && !state.pane_id.empty()) {
              pane_id = state.pane_id;
              break;
            }
          }
        }
        if (!pane_id.empty()) {
          web = live_manager->GetBrowserSurface(pane_id);
          devtools = live_manager->GetDevTools(pane_id);
          web_state["pane_id"] = pane_id;
        }
      }
    }
    const std::string url = web ? web->GetMainUrl() : std::string();
    web_state["url"] = url;

    PostDelayedToUi(task_runner, total_budget_ms, [weak = weak_from_this()]() {
      if (auto self = weak.lock()) {
        self->OnTotalTimeout();
      }
    });

    if (!web || !devtools) {
      web_state["scroll_ratio"] = 0.0;
      web_state["captured_at_ms"] = NowUnixMs();
      web_state["errors"] = nlohmann::json::array({"web_panel_unavailable"});
      Finish();
      return;
    }
    if (!IsHttpUrl(url)) {
      web_state["scroll_ratio"] = 0.0;
      web_state["captured_at_ms"] = NowUnixMs();
      web_state["errors"] = nlohmann::json::array({"scheme_disallowed"});
      Finish();
      return;
    }

    panel_pending = true;
    PostDelayedToUi(task_runner, per_panel_budget_ms, [weak = weak_from_this()]() {
      if (auto self = weak.lock()) {
        self->OnPanelTimeout();
      }
    });

    nlohmann::json p;
    p["expression"] =
        "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight, t: document.title})";
    p["returnByValue"] = true;
    p["awaitPromise"] = true;

    devtools->Execute(
        "Runtime.evaluate", p,
        [weak = weak_from_this()](bool ok, const nlohmann::json& eval_payload,
                                  const std::string& error) {
          if (auto self = weak.lock()) {
            self->OnPanelResult(ok, eval_payload, error);
          }
        });
  }

  void OnTotalTimeout() {
    if (finished || !panel_pending) {
      return;
    }
    panel_pending = false;
    web_state["scroll_ratio"] = 0.0;
    web_state["captured_at_ms"] = NowUnixMs();
    web_state["errors"] = nlohmann::json::array({"capture_timeout"});
    Finish();
  }

  void OnPanelTimeout() {
    if (finished || !panel_pending) {
      return;
    }
    panel_pending = false;
    web_state["scroll_ratio"] = 0.0;
    web_state["captured_at_ms"] = NowUnixMs();
    web_state["errors"] = nlohmann::json::array({"evaluate_timeout"});
    Finish();
  }

  void OnPanelResult(bool ok, const nlohmann::json& eval_payload,
                     const std::string& error) {
    if (finished || !panel_pending) {
      return;
    }
    panel_pending = false;
    web_state["captured_at_ms"] = NowUnixMs();
    if (!ok) {
      web_state["scroll_ratio"] = 0.0;
      web_state["errors"] = nlohmann::json::array({error});
      Finish();
      return;
    }

    const auto value =
        eval_payload.value("result", nlohmann::json::object()).value("value",
                                                                     nlohmann::json());
    if (!value.is_object()) {
      web_state["scroll_ratio"] = 0.0;
      web_state["errors"] = nlohmann::json::array({"invalid_eval_result"});
      Finish();
      return;
    }

    const double y = value.value("y", 0.0);
    const double h = value.value("h", 0.0);
    const double vh = value.value("vh", 0.0);
    const std::string title = value.value("t", "");
    if (!title.empty()) {
      web_state["title"] = title;
    }
    if (vh > 0.0) {
      web_state["viewport_h"] = vh;
    }
    if (h > 0.0) {
      web_state["content_h"] = h;
    }
    const double denom = std::max(1.0, h - vh);
    const double ratio = std::clamp(y / denom, 0.0, 1.0);
    web_state["scroll_ratio"] = ratio;
    Finish();
  }

  void Finish() {
    if (finished) {
      return;
    }
    finished = true;
    payload["web_states"] = nlohmann::json::array({web_state});

    SnapshotCreateParams params;
    params.title = "Auto Snapshot (" + event.reason + ")";
    params.kind = "auto";
    params.reason = event.reason;
    params.pinned = false;
    params.idem = idem_key;
    params.payload = payload;

    auto future = worker->Post([params](store::StoreApi& api) {
      bool exists = false;
      std::string err;
      if (!SnapshotIdemExists(api, kWorkspaceRootBlockId, params.idem.value_or(""),
                              &exists, &err)) {
        spdlog::warn("AutoSnapshot idem check failed reason={} error={}",
                     params.reason, err.empty() ? "unknown" : err);
        return;
      }
      if (exists) {
        return;
      }
      SnapshotRecord record;
      if (!CreateSnapshotBlock(api, params, &record, &err)) {
        spdlog::warn("AutoSnapshot create failed reason={} error={}",
                     params.reason, err.empty() ? "unknown" : err);
        return;
      }
      int deleted = 0;
      EnforceAutoSnapshotRetention(api, kWorkspaceRootBlockId,
                                   kAutoSnapshotRetentionMax, &deleted, nullptr);
    });
    // A stopped/failed-to-init store worker rejects the task synchronously, so
    // a ready future here can only mean failure worth logging.
    if (future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      try {
        future.get();
      } catch (const std::exception& e) {
        spdlog::warn("AutoSnapshot store post failed reason={} error={}",
                     event.reason, e.what());
      }
    }
    if (on_finished) {
      on_finished();
    }
  }
};

}  // namespace

Snapshotter::Snapshotter(std::shared_ptr<store::StoreWorker> worker,
                         std::shared_ptr<shell_api::ITaskRunner> task_runner,
                         MainWindow* main_window)
    : worker_(std::move(worker)),
      task_runner_(std::move(task_runner)),
      main_window_(main_window) {}

Snapshotter::~Snapshotter() {
  alive_->store(false);
  active_capture_.reset();
}

void Snapshotter::OnLogEvent(const store::LogEventIndexRow& row) {
  const auto reason = MapEventTypeToReason(row.event_type);
  if (!reason) {
    return;
  }
  const int64_t ts_ms = row.ts_ms > 0 ? row.ts_ms : NowUnixMs();
  const std::string event_key = BuildEventKey(row);

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!pending_ || ts_ms - pending_->last_ts_ms > 2000) {
      pending_ = PendingEvent{ts_ms, *reason, event_key};
    } else {
      pending_->last_ts_ms = ts_ms;
      if (ReasonPriority(*reason) > ReasonPriority(pending_->reason)) {
        pending_->reason = *reason;
        pending_->event_key = event_key;
      }
    }
  }

  const auto gen = ++generation_;
  PostDelayedToUi(task_runner_, 2000, [this, gen, alive = alive_]() {
    if (!alive->load()) {
      return;
    }
    FlushIfDue(gen);
  });
}

void Snapshotter::FlushIfDue(uint64_t generation) {
  if (generation_.load() != generation) {
    return;
  }
  PendingEvent pending;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!pending_) {
      return;
    }
    pending = *pending_;
    pending_.reset();
  }
  if (!main_window_ || !worker_) {
    return;
  }

  auto ctx = std::make_shared<AutoSnapshotCaptureContext>();
  ctx->worker = worker_;
  ctx->task_runner = task_runner_;
  ctx->main_window = main_window_;
  ctx->event = pending;
  ctx->idem_key =
      BuildIdemKey(kWorkspaceRootBlockId, pending.event_key, pending.reason);
  ctx->on_finished = [this, alive = alive_]() {
    if (alive->load()) {
      active_capture_.reset();
    }
  };
  // The context's own callbacks hold only weak references, so this member is
  // the strong owner: without it the healthy async DevTools path would destroy
  // the context before Finish() and never persist the snapshot. The total
  // budget timeout guarantees Finish() runs and releases it.
  active_capture_ = ctx;
  ctx->Start();
}

}  // namespace aw::integrations
