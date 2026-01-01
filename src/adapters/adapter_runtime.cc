#include "adapters/adapter_runtime.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "adapters/rebuild_wizard.h"
#include "audit/action_log.h"
#include "bridge/snapshot.h"
#include "include/cef_frame.h"
#include "include/cef_task.h"
#include "spdlog/spdlog.h"

namespace aw::adapters {
namespace {

class LambdaTask final : public CefTask {
 public:
  explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
  void Execute() override { fn_(); }

 private:
  std::function<void()> fn_;
  IMPLEMENT_REFCOUNTING(LambdaTask);
};

void PostDelayed(int delay_ms, std::function<void()> fn) {
  CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
}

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

std::string NewRunId() {
  static std::atomic<uint64_t> counter{1};
  const auto v = counter.fetch_add(1);
  return "run_" + std::to_string(v);
}

const StateSpec* FindState(const AdapterSpec& spec, const std::string& id) {
  for (const auto& s : spec.states) {
    if (s.id == id) return &s;
  }
  return nullptr;
}

const ElementSpec* FindElement(const StateSpec& state, const std::string& name) {
  for (const auto& e : state.elements) {
    if (e.name == name) return &e;
  }
  return nullptr;
}

bool UrlContains(const std::string& url, const std::string& needle) {
  return !needle.empty() && url.find(needle) != std::string::npos;
}

nlohmann::json MakeLogEntry(std::string level,
                            std::string kind,
                            const std::string& run_id,
                            const std::string& origin,
                            const std::string& url,
                            const std::string& adapter_id,
                            const std::string& state_id,
                            std::optional<int> step,
                            nlohmann::json payload) {
  nlohmann::json j;
  j["ts"] = NowIsoUtc();
  j["level"] = std::move(level);
  j["kind"] = std::move(kind);
  j["run_id"] = run_id;
  j["origin"] = origin;
  j["url"] = url;
  j["adapter_id"] = adapter_id;
  j["state_id"] = state_id;
  if (step) {
    j["step"] = *step;
  }
  j["payload"] = payload.is_null() ? nlohmann::json::object() : payload;
  return j;
}

AdapterSpec CreateDemoAdapter(const std::string& adapter_id, const bridge::Snapshot& snapshot) {
  AdapterSpec spec;
  spec.adapter_id = adapter_id;
  spec.version = 0;
  spec.match.origin = snapshot.origin;
  spec.fingerprint.method = "ax_tree_hash";
  spec.fingerprint.hash = snapshot.ax_tree_hash;
  spec.entry_state = "start";

  std::string primary_button_name;
  for (const auto& it : snapshot.interactables) {
    if (it.role == "button") {
      primary_button_name = it.name;
      break;
    }
  }
  if (primary_button_name.empty()) {
    primary_button_name = "Continue";
  }

  StateSpec start;
  start.id = "start";
  start.elements.push_back(ElementSpec{
      .name = "primary_action",
      .locators =
          {
              Locator{.type = "ax",
                      .ax = LocatorAx{.role = "button", .name = primary_button_name}},
              Locator{.type = "text", .text = LocatorText{.contains = primary_button_name}},
              // Demo-site convenience locator (if present).
              Locator{.type = "css", .css = LocatorCss{.selector = "#primary-action"}},
          },
  });

  TransitionSpec click;
  click.on = "click";
  click.element = "primary_action";
  click.params = nlohmann::json::object();
  click.then_goto = "done";
  click.post_assert.push_back(AssertSpec{.kind = "url_contains", .value = "step2"});
  start.transitions.push_back(click);

  StateSpec done;
  done.id = "done";
  done.assert.push_back(AssertSpec{.kind = "url_contains", .value = "step2"});

  spec.states.push_back(std::move(start));
  spec.states.push_back(std::move(done));
  return spec;
}

struct Rect {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
};

std::optional<Rect> ParseRect(const nlohmann::json& j) {
  if (!j.is_object()) return std::nullopt;
  if (!j.contains("x") || !j.contains("y") || !j.contains("width") || !j.contains("height")) {
    return std::nullopt;
  }
  Rect r;
  r.x = j.value("x", 0.0);
  r.y = j.value("y", 0.0);
  r.width = j.value("width", 0.0);
  r.height = j.value("height", 0.0);
  if (r.width <= 0 || r.height <= 0) return std::nullopt;
  return r;
}

std::string QuoteJs(const std::string& s) {
  return nlohmann::json(s).dump();
}

std::string BuildFindRectExpression(const Locator& locator) {
  if (locator.type == "css" && locator.css) {
    const auto sel = QuoteJs(locator.css->selector);
    return "(() => { const sel=" + sel +
           "; const el=document.querySelector(sel); if(!el) return {ok:false}; const r=el.getBoundingClientRect(); return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}}; })()";
  }

  if (locator.type == "text" && locator.text) {
    const auto needle = QuoteJs(locator.text->contains);
    return "(() => { const needle=" + needle +
           "; const cands=[...document.querySelectorAll('button,a,[role=\"button\"],[role=\"link\"],input,textarea')];"
           " function nameOf(el){ return (el.getAttribute('aria-label')||el.innerText||el.value||el.placeholder||'').trim(); }"
           " for(const el of cands){ const n=nameOf(el); if(!n) continue; if(n.includes(needle)){ const r=el.getBoundingClientRect(); if(r.width>0&&r.height>0) return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}, name:n}; } }"
           " return {ok:false}; })()";
  }

  if (locator.type == "ax" && locator.ax) {
    const auto role = QuoteJs(locator.ax->role);
    const auto name = QuoteJs(locator.ax->name);
    return "(() => { const role=(" + role +
           ").toLowerCase(); const name=" + name +
           "; let sel='*';"
           " if(role==='button') sel='button,[role=\"button\"]';"
           " else if(role==='link') sel='a,[role=\"link\"]';"
           " else if(role==='textbox') sel='input,textarea,[role=\"textbox\"]';"
           " else if(role==='checkbox') sel='input[type=\"checkbox\"],[role=\"checkbox\"]';"
           " const cands=[...document.querySelectorAll(sel)];"
           " function nameOf(el){ return (el.getAttribute('aria-label')||el.innerText||el.value||el.placeholder||'').trim(); }"
           " for(const el of cands){ const n=nameOf(el); if(!n) continue; if(n===name){ const r=el.getBoundingClientRect(); if(r.width>0&&r.height>0) return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}, name:n}; } }"
           " return {ok:false}; })()";
  }

  return "(() => ({ok:false}))()";
}

struct RunContext : public std::enable_shared_from_this<RunContext> {
  std::shared_ptr<AdapterStore> store;
  CefRefPtr<CefBrowser> browser;
  CefRefPtr<bridge::DevToolsClient> devtools;
  bridge::RiskPolicy* risk_policy = nullptr;

  std::string adapter_id;
  std::string start_url;
  AdapterRuntime::Callback final_cb;

  std::string run_id = NewRunId();
  std::string origin;
  std::string url;
  std::string state_id;
  int step = 0;

  bool cache_hit = false;
  AdapterSpec spec;
  bridge::Snapshot snapshot;

  bool finished = false;

  void Log(const std::string& level, const std::string& kind, nlohmann::json payload) {
    audit::GlobalActionLog().Append(MakeLogEntry(level, kind, run_id, origin, url, adapter_id,
                                                 state_id, step, std::move(payload)));
  }

  void Finish(const RunResult& r) {
    if (finished) return;
    finished = true;
    final_cb(r);
  }

  void Fail(const std::string& error) {
    spdlog::warn("Adapter run failed: {}", error);
    Log("error", "adapter_run_failed", {{"error", error}});
    RunResult r;
    r.ok = false;
    r.error = error;
    Finish(r);
  }

  void RequireRebuild(const std::string& element_name, const std::string& reason) {
    Log("warn", "rebuild_enter", {{"element_name", element_name}, {"reason", reason}});
    RebuildRequest rr;
    rr.adapter_id = adapter_id;
    rr.element_name = element_name;
    rr.reason = reason;
    rr.candidates = snapshot.interactables;

    RunResult r;
    r.ok = false;
    r.error = "REBUILD_REQUIRED";
    r.payload = nlohmann::json{
        {"status", "REBUILD"},
        {"rebuild", RebuildWizard{}.ToJson(rr)},
        {"snapshot", snapshot},
    };
    Finish(r);
  }

  void Start() {
    url = start_url;
    Log("info", "adapter_run_start", {{"start_url", start_url}});
    browser->GetMainFrame()->LoadURL(start_url);
    WaitReadyState(/*attempt=*/0);
  }

  void WaitReadyState(int attempt) {
    if (attempt > 50) {
      Fail("timeout waiting for document.readyState");
      return;
    }
    if (!devtools) {
      Fail("devtools unavailable");
      return;
    }

    nlohmann::json p;
    p["expression"] = "document.readyState";
    p["returnByValue"] = true;
    p["awaitPromise"] = true;
    devtools->Execute("Runtime.evaluate", p,
                      [self = shared_from_this(), attempt](bool ok,
                                                           const nlohmann::json& payload,
                                                           const std::string& error) {
                        if (!ok) {
                          self->Fail(error);
                          return;
                        }
                        const auto value =
                            payload.value("result", nlohmann::json::object()).value("value", "");
                        if (value == "interactive" || value == "complete") {
                          self->TakeSnapshot();
                          return;
                        }
                        PostDelayed(100, [self, attempt] { self->WaitReadyState(attempt + 1); });
                      });
  }

  void TakeSnapshot() {
    url = browser->GetMainFrame()->GetURL().ToString();
    Log("info", "snapshot_request", {});
    devtools->Execute(
        "Accessibility.getFullAXTree", nlohmann::json::object(),
        [self = shared_from_this()](bool ok, const nlohmann::json& payload,
                                    const std::string& error) {
          if (!ok) {
            self->Fail(error);
            return;
          }
          self->snapshot = bridge::BuildSnapshotFromAxTree(
              self->browser->GetMainFrame()->GetURL().ToString(), /*title=*/"", payload);
          self->origin = self->snapshot.origin;
          self->url = self->snapshot.url;
          self->Log("info", "snapshot", {{"ax_tree_hash", self->snapshot.ax_tree_hash}});
          self->LoadOrCreateAdapter();
        });
  }

  void LoadOrCreateAdapter() {
    if (!store) {
      Fail("adapter store unavailable");
      return;
    }
    std::string err;
    auto loaded = store->Load(adapter_id, &err);
    if (!loaded) {
      cache_hit = false;
      spec = CreateDemoAdapter(adapter_id, snapshot);
      std::string save_err;
      if (!store->Save(spec, &save_err)) {
        Fail("failed to save new adapter: " + save_err);
        return;
      }
      Log("info", "adapter_created", {{"cache_hit", false}});
    } else {
      cache_hit = true;
      spec = std::move(*loaded);
      Log("info", "adapter_loaded", {{"cache_hit", true}});
    }

    if (spec.match.origin != snapshot.origin) {
      RequireRebuild("primary_action", "origin mismatch");
      return;
    }

    if (spec.fingerprint.method == "ax_tree_hash" &&
        spec.fingerprint.hash != snapshot.ax_tree_hash) {
      RequireRebuild("primary_action", "fingerprint mismatch");
      return;
    }

    RunState(spec.entry_state);
  }

  void RunState(const std::string& next_state) {
    state_id = next_state;
    const auto* state = FindState(spec, next_state);
    if (!state) {
      Fail("state not found: " + next_state);
      return;
    }

    if (state->transitions.empty()) {
      Log("info", "adapter_run_success", {{"cache_hit", cache_hit}});
      RunResult r;
      r.ok = true;
      r.payload = nlohmann::json{{"status", "SUCCESS"}, {"cache_hit", cache_hit}};
      Finish(r);
      return;
    }

    // v0: execute the first transition (most adapters are linear in MVP).
    const auto& tr = state->transitions.front();
    step = 0;
    ExecuteTransition(*state, tr);
  }

  void ExecuteTransition(const StateSpec& state, const TransitionSpec& tr) {
    const auto* element = FindElement(state, tr.element);
    if (!element) {
      Fail("element not found: " + tr.element);
      return;
    }

    if (risk_policy) {
      const auto decision = risk_policy->Check(origin, tr.on, {{"element", tr.element}});
      if (!decision.allowed) {
        Log("audit", "action_denied", {{"action", tr.on}, {"reason", decision.reason}});
        Fail(decision.reason);
        return;
      }
    }

    if (tr.on == "click") {
      TryLocateAndClick(*element, /*locator_index=*/0,
                        [self = shared_from_this(), tr](bool ok, const std::string& reason) {
                          if (!ok) {
                            self->RequireRebuild(tr.element, reason);
                            return;
                          }
                          self->CheckPostAsserts(tr);
                        });
      return;
    }

    if (tr.on == "type") {
      const auto text = tr.params.value("text", "");
      if (text.empty()) {
        Fail("type transition missing params.text");
        return;
      }
      // Focus first (click), then dispatch key events.
      TryLocateAndClick(
          *element, /*locator_index=*/0,
          [self = shared_from_this(), tr, text](bool ok, const std::string& reason) {
            if (!ok) {
              self->RequireRebuild(tr.element, reason);
              return;
            }
            self->DispatchTypeText(text, /*index=*/0,
                                   [self, tr](bool ok2, const std::string& reason2) {
                                     if (!ok2) {
                                       self->RequireRebuild(tr.element, reason2);
                                       return;
                                     }
                                     self->CheckPostAsserts(tr);
                                   });
          });
      return;
    }

    Fail("unsupported transition.on: " + tr.on);
  }

  void TryLocateAndClick(const ElementSpec& element,
                         size_t locator_index,
                         std::function<void(bool ok, const std::string& reason)> cb) {
    if (locator_index >= element.locators.size()) {
      cb(false, "locator not found");
      return;
    }

    const auto& locator = element.locators[locator_index];
    const auto expr = BuildFindRectExpression(locator);

    nlohmann::json p;
    p["expression"] = expr;
    p["returnByValue"] = true;
    p["awaitPromise"] = true;

    Log("info", "locate_attempt", {{"element", element.name}, {"locator_type", locator.type}});

    devtools->Execute("Runtime.evaluate", p,
                      [self = shared_from_this(), &element, locator_index, cb](
                          bool ok, const nlohmann::json& payload, const std::string& error) {
                        if (!ok) {
                          cb(false, error);
                          return;
                        }
                        const auto value =
                            payload.value("result", nlohmann::json::object()).value("value",
                                                                                    nlohmann::json());
                        const bool found = value.value("ok", false);
                        if (!found) {
                          self->TryLocateAndClick(element, locator_index + 1, cb);
                          return;
                        }
                        const auto rect_j = value.value("rect", nlohmann::json::object());
                        const auto rect = ParseRect(rect_j);
                        if (!rect) {
                          self->TryLocateAndClick(element, locator_index + 1, cb);
                          return;
                        }
                        self->DispatchClick(*rect, cb);
                      });
  }

  void DispatchClick(const Rect& r,
                     std::function<void(bool ok, const std::string& reason)> cb) {
    const double x = r.x + r.width / 2.0;
    const double y = r.y + r.height / 2.0;

    Log("info", "action_attempt", {{"action", "click"}, {"x", x}, {"y", y}});

    auto event_params = [x, y](const char* type) {
      nlohmann::json p;
      p["type"] = type;
      p["x"] = x;
      p["y"] = y;
      p["button"] = "left";
      p["buttons"] = (std::string(type) == "mousePressed") ? 1 : 0;
      p["clickCount"] = 1;
      return p;
    };

    devtools->Execute("Input.dispatchMouseEvent", event_params("mouseMoved"),
                      [self = shared_from_this(), event_params, cb](bool ok,
                                                                    const nlohmann::json&,
                                                                    const std::string& error) {
                        if (!ok) {
                          cb(false, error);
                          return;
                        }
                        self->devtools->Execute(
                            "Input.dispatchMouseEvent", event_params("mousePressed"),
                            [self, event_params, cb](bool ok2, const nlohmann::json&,
                                                     const std::string& error2) {
                              if (!ok2) {
                                cb(false, error2);
                                return;
                              }
                              self->devtools->Execute(
                                  "Input.dispatchMouseEvent",
                                  event_params("mouseReleased"),
                                  [self, cb](bool ok3, const nlohmann::json&,
                                             const std::string& error3) {
                                    if (!ok3) {
                                      cb(false, error3);
                                      return;
                                    }
                                    self->Log("info", "action_success",
                                              {{"action", "click"}});
                                    cb(true, "");
                                  });
                            });
                      });
  }

  void DispatchTypeText(const std::string& text,
                        size_t index,
                        std::function<void(bool ok, const std::string& reason)> cb) {
    if (index == 0) {
      Log("info", "action_attempt", {{"action", "type"}, {"len", text.size()}});
    }
    if (index >= text.size()) {
      Log("info", "action_success", {{"action", "type"}});
      cb(true, "");
      return;
    }

    const std::string ch(1, text[index]);
    nlohmann::json p;
    p["type"] = "char";
    p["text"] = ch;
    p["unmodifiedText"] = ch;

    devtools->Execute(
        "Input.dispatchKeyEvent", p,
        [self = shared_from_this(), text, index, cb](bool ok, const nlohmann::json&,
                                                     const std::string& error) {
          if (!ok) {
            cb(false, error);
            return;
          }
          self->DispatchTypeText(text, index + 1, cb);
        });
  }

  void CheckPostAsserts(const TransitionSpec& tr) {
    if (tr.post_assert.empty()) {
      RunState(tr.then_goto);
      return;
    }

    // MVP: support url_contains only.
    for (const auto& a : tr.post_assert) {
      if (a.kind != "url_contains") {
        continue;
      }
      WaitForUrlContains(a.value, /*attempt=*/0,
                         [self = shared_from_this(), tr](bool ok) {
                           if (!ok) {
                             self->RequireRebuild(tr.element, "post_assert url_contains failed");
                             return;
                           }
                           self->RunState(tr.then_goto);
                         });
      return;
    }

    RunState(tr.then_goto);
  }

  void WaitForUrlContains(const std::string& needle, int attempt, std::function<void(bool)> done) {
    if (attempt > 50) {
      done(false);
      return;
    }
    const auto cur = browser->GetMainFrame()->GetURL().ToString();
    url = cur;
    if (UrlContains(cur, needle)) {
      done(true);
      return;
    }
    PostDelayed(100, [self = shared_from_this(), needle, attempt, done] {
      self->WaitForUrlContains(needle, attempt + 1, done);
    });
  }
};

}  // namespace

AdapterRuntime::AdapterRuntime(std::shared_ptr<AdapterStore> store,
                               CefRefPtr<CefBrowser> web_browser,
                               CefRefPtr<bridge::DevToolsClient> devtools,
                               bridge::RiskPolicy* risk_policy)
    : store_(std::move(store)),
      web_browser_(std::move(web_browser)),
      devtools_(std::move(devtools)),
      risk_policy_(risk_policy) {}

void AdapterRuntime::Run(const std::string& adapter_id,
                         const std::string& start_url,
                         Callback cb) {
  if (!store_) {
    RunResult r;
    r.ok = false;
    r.error = "adapter store not available";
    cb(r);
    return;
  }
  if (!web_browser_ || !devtools_) {
    RunResult r;
    r.ok = false;
    r.error = "web browser/devtools not available";
    cb(r);
    return;
  }

  auto ctx = std::make_shared<RunContext>();
  ctx->store = store_;
  ctx->browser = web_browser_;
  ctx->devtools = devtools_;
  ctx->risk_policy = risk_policy_;
  ctx->adapter_id = adapter_id;
  ctx->start_url = start_url;
  ctx->final_cb = std::move(cb);
  ctx->state_id = "";
  ctx->Start();
}

}  // namespace aw::adapters
