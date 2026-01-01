#include "adapters/adapter_runtime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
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

std::string ExtractOriginFromUrl(const std::string& url) {
  const auto scheme_pos = url.find("://");
  if (scheme_pos == std::string::npos) {
    return "";
  }
  const auto rest = url.substr(scheme_pos + 3);
  const auto slash_pos = rest.find('/');
  const auto hostport = (slash_pos == std::string::npos) ? rest : rest.substr(0, slash_pos);
  return url.substr(0, scheme_pos + 3) + hostport;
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

const ElementSpec* FindElementInSpec(const AdapterSpec& spec, const std::string& name) {
  for (const auto& st : spec.states) {
    if (const auto* el = FindElement(st, name)) {
      return el;
    }
  }
  return nullptr;
}

bool UrlContains(const std::string& url, const std::string& needle) {
  return !needle.empty() && url.find(needle) != std::string::npos;
}

std::string NormalizeName(std::string s) {
  std::string out;
  out.reserve(s.size());
  bool last_space = false;
  for (unsigned char c : s) {
    if (c == '\r' || c == '\n' || c == '\t') {
      c = ' ';
    }
    if (c == ' ') {
      if (last_space) {
        continue;
      }
      last_space = true;
      out.push_back(' ');
      continue;
    }
    last_space = false;
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<unsigned char>(c - 'A' + 'a');
    }
    out.push_back(static_cast<char>(c));
  }
  if (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}

bool UrlMatchesPrefix(const std::string& url,
                      const std::string& origin,
                      const std::string& prefix) {
  if (prefix.empty()) {
    return true;
  }
  if (prefix.find("://") != std::string::npos) {
    return url.rfind(prefix, 0) == 0;
  }
  if (origin.empty()) {
    return false;
  }
  if (prefix.front() == '/') {
    return url.rfind(origin + prefix, 0) == 0;
  }
  return url.rfind(origin + "/" + prefix, 0) == 0;
}

bool UrlMatchesAnyPrefix(const std::string& url, const Match& match) {
  if (match.url_prefixes.empty()) {
    return true;
  }
  for (const auto& prefix : match.url_prefixes) {
    if (UrlMatchesPrefix(url, match.origin, prefix)) {
      return true;
    }
  }
  return false;
}

struct ExpectedDescriptor {
  std::string role;
  std::string name;
};

ExpectedDescriptor ExtractExpectedDescriptor(const ElementSpec& element) {
  ExpectedDescriptor out;
  for (const auto& loc : element.locators) {
    if (loc.type == "ax" && loc.ax) {
      out.role = loc.ax->role;
      out.name = loc.ax->name;
      return out;
    }
  }
  for (const auto& loc : element.locators) {
    if (loc.type == "text" && loc.text) {
      out.name = loc.text->contains;
      return out;
    }
  }
  return out;
}

double ScoreRoleMatch(const std::string& expected_role, const std::string& candidate_role) {
  if (expected_role.empty()) {
    return 0.0;
  }
  return NormalizeName(expected_role) == NormalizeName(candidate_role) ? 1.0 : 0.0;
}

double ScoreNameMatch(const std::string& expected_name, const std::string& candidate_name) {
  const auto expected = NormalizeName(expected_name);
  const auto candidate = NormalizeName(candidate_name);
  if (expected.empty() || candidate.empty()) {
    return 0.0;
  }
  if (expected == candidate) {
    return 1.0;
  }
  if (candidate.find(expected) != std::string::npos ||
      expected.find(candidate) != std::string::npos) {
    return 0.6;
  }
  return 0.0;
}

struct RankedCandidate {
  bridge::Interactable candidate;
  double score_total = 0.0;
  double score_role = 0.0;
  double score_name = 0.0;
};

std::vector<RankedCandidate> RankCandidates(const ElementSpec& element,
                                            const std::vector<bridge::Interactable>& candidates) {
  std::vector<RankedCandidate> out;
  out.reserve(candidates.size());
  const auto expected = ExtractExpectedDescriptor(element);
  for (const auto& c : candidates) {
    RankedCandidate r;
    r.candidate = c;
    r.score_role = ScoreRoleMatch(expected.role, c.role);
    r.score_name = ScoreNameMatch(expected.name, c.name);
    if (expected.role.empty()) {
      r.score_total = r.score_name;
    } else {
      r.score_total = r.score_role * 0.6 + r.score_name * 0.4;
    }
    out.push_back(std::move(r));
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const RankedCandidate& a, const RankedCandidate& b) {
                     if (a.score_total != b.score_total) {
                       return a.score_total > b.score_total;
                     }
                     if (a.score_role != b.score_role) {
                       return a.score_role > b.score_role;
                     }
                     if (a.score_name != b.score_name) {
                       return a.score_name > b.score_name;
                     }
                     if (a.candidate.role != b.candidate.role) {
                       return a.candidate.role < b.candidate.role;
                     }
                     if (a.candidate.name != b.candidate.name) {
                       return a.candidate.name < b.candidate.name;
                     }
                     return a.candidate.element_id < b.candidate.element_id;
                   });
  return out;
}

constexpr size_t kMaxRebuildCandidatesLogged = 200;
constexpr size_t kMaxRebuildRecommendations = 10;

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
  spec.spec_version = "0.1";
  spec.version = 0;
  spec.match.origin = snapshot.origin;
  spec.fingerprint.method = "ax_tree_hash";
  spec.fingerprint.hash = snapshot.ax_tree_hash;
  spec.fingerprint.parts = ComputeFingerprintParts(snapshot);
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
  ~RunContext() { spdlog::debug("RunContext destroyed"); }
  std::shared_ptr<AdapterStore> store;
  CefRefPtr<CefBrowser> browser;
  CefRefPtr<bridge::DevToolsClient> devtools;
  bridge::RiskPolicy* risk_policy = nullptr;

  std::string adapter_id;
  std::string start_url;
  AdapterRuntime::Callback final_cb;
  RunOptions options;

  std::string run_id = NewRunId();
  std::string origin;
  std::string url;
  std::string state_id;
  int step = 0;
  std::chrono::steady_clock::time_point overall_deadline;
  std::chrono::steady_clock::time_point step_deadline;

  bool cache_hit = false;
  AdapterSpec spec;
  bridge::Snapshot snapshot;
  FingerprintParts snapshot_parts;

  bool finished = false;

  void InitDeadlines() {
    const auto now = std::chrono::steady_clock::now();
    overall_deadline = now + std::chrono::milliseconds(options.overall_timeout_ms);
    step_deadline = now + std::chrono::milliseconds(options.step_timeout_ms);
  }

  int StateTimeoutMs() const {
    if (spec.timeouts && spec.timeouts->state_ms) {
      return *spec.timeouts->state_ms;
    }
    return options.step_timeout_ms;
  }

  int TransitionTimeoutMs() const {
    if (spec.timeouts && spec.timeouts->transition_ms) {
      return *spec.timeouts->transition_ms;
    }
    return options.step_timeout_ms;
  }

  void ResetStepDeadline(int timeout_ms) {
    step_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  }

  void ResetStepDeadline() { ResetStepDeadline(options.step_timeout_ms); }

  bool IsTimedOut() const {
    const auto now = std::chrono::steady_clock::now();
    return now >= overall_deadline || now >= step_deadline;
  }

  int ElapsedMs(std::chrono::steady_clock::time_point start) const {
    return static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count());
  }

  nlohmann::json MakeTimeoutDetails(const std::string& predicate,
                                    std::chrono::steady_clock::time_point start) const {
    return nlohmann::json{
        {"step", step},
        {"predicate", predicate},
        {"elapsed_ms", ElapsedMs(start)},
        {"url", url},
        {"origin", origin},
    };
  }

  nlohmann::json MakeMissingElementDetail(const std::string& element_name) const {
    return nlohmann::json{{"missing_elements", nlohmann::json::array({element_name})}};
  }

  nlohmann::json MakeAssertionFailureDetail(const std::string& assertion) const {
    return nlohmann::json{{"assertions_failed", nlohmann::json::array({assertion})}};
  }

  nlohmann::json MakeFingerprintMismatchDetail() const {
    nlohmann::json detail;
    nlohmann::json expected = nlohmann::json::object();
    nlohmann::json actual = nlohmann::json::object();
    std::vector<std::string> mismatched;

    if (spec.fingerprint.parts) {
      const auto& parts = *spec.fingerprint.parts;
      expected["ax_struct_hash"] = parts.ax_struct_hash;
      expected["title_hash"] = parts.title_hash;
      expected["roles_hist_hash"] = parts.roles_hist_hash;
      expected["anchors_hash"] = parts.anchors_hash;

      actual["ax_struct_hash"] = snapshot_parts.ax_struct_hash;
      actual["title_hash"] = snapshot_parts.title_hash;
      actual["roles_hist_hash"] = snapshot_parts.roles_hist_hash;
      actual["anchors_hash"] = snapshot_parts.anchors_hash;

      if (parts.ax_struct_hash != snapshot_parts.ax_struct_hash) {
        mismatched.push_back("ax_struct_hash");
      }
      if (parts.title_hash != snapshot_parts.title_hash) {
        mismatched.push_back("title_hash");
      }
      if (parts.roles_hist_hash != snapshot_parts.roles_hist_hash) {
        mismatched.push_back("roles_hist_hash");
      }
      if (parts.anchors_hash != snapshot_parts.anchors_hash) {
        mismatched.push_back("anchors_hash");
      }
    } else {
      expected["ax_struct_hash"] = spec.fingerprint.hash;
      actual["ax_struct_hash"] = snapshot_parts.ax_struct_hash;
      if (spec.fingerprint.hash != snapshot_parts.ax_struct_hash) {
        mismatched.push_back("ax_struct_hash");
      }
      detail["parts_missing"] =
          nlohmann::json::array({"title_hash", "roles_hist_hash", "anchors_hash"});
    }

    detail["parts_expected"] = expected;
    detail["parts_actual"] = actual;
    detail["parts_mismatched"] = mismatched;
    return detail;
  }

  bool FingerprintMismatch(nlohmann::json* detail) const {
    if (spec.fingerprint.method != "ax_tree_hash") {
      return false;
    }
    if (spec.spec_version == "0.1" && spec.fingerprint.parts) {
      const auto& parts = *spec.fingerprint.parts;
      const bool mismatch = parts.ax_struct_hash != snapshot_parts.ax_struct_hash ||
                            parts.title_hash != snapshot_parts.title_hash ||
                            parts.roles_hist_hash != snapshot_parts.roles_hist_hash ||
                            parts.anchors_hash != snapshot_parts.anchors_hash;
      if (mismatch && detail) {
        *detail = MakeFingerprintMismatchDetail();
      }
      return mismatch;
    }
    if (spec.fingerprint.hash != snapshot_parts.ax_struct_hash) {
      if (detail) {
        *detail = MakeFingerprintMismatchDetail();
      }
      return true;
    }
    return false;
  }

  std::chrono::steady_clock::time_point BeginWait(const std::string& predicate,
                                                  nlohmann::json extra = nlohmann::json()) {
    nlohmann::json payload;
    payload["predicate"] = predicate;
    if (extra.is_object()) {
      for (auto it = extra.begin(); it != extra.end(); ++it) {
        payload[it.key()] = it.value();
      }
    }
    Log("info", "wait_start", std::move(payload));
    return std::chrono::steady_clock::now();
  }

  void LogWaitOk(const std::string& predicate,
                 std::chrono::steady_clock::time_point start,
                 nlohmann::json extra = nlohmann::json()) {
    nlohmann::json payload;
    payload["predicate"] = predicate;
    payload["elapsed_ms"] = ElapsedMs(start);
    if (extra.is_object()) {
      for (auto it = extra.begin(); it != extra.end(); ++it) {
        payload[it.key()] = it.value();
      }
    }
    Log("info", "wait_ok", std::move(payload));
  }

  void LogWaitTimeout(const std::string& predicate,
                      std::chrono::steady_clock::time_point start) {
    Log("error", "wait_timeout", MakeTimeoutDetails(predicate, start));
  }

  void Log(const std::string& level, const std::string& kind, nlohmann::json payload) {
    audit::GlobalActionLog().Append(MakeLogEntry(level, kind, run_id, origin, url, adapter_id,
                                                 state_id, step, std::move(payload)));
  }

  void Finish(const RunResult& r) {
    if (finished) return;
    finished = true;
    final_cb(r);
  }

  void FailWithDetails(const std::string& error, const nlohmann::json& details) {
    spdlog::warn("Adapter run failed: {}", error);
    nlohmann::json payload{{"error", error}};
    if (details.is_object() && !details.empty()) {
      payload["timeout"] = details;
    }
    Log("error", "adapter_run_failed", std::move(payload));
    RunResult r;
    r.ok = false;
    r.error = error;
    if (details.is_object() && !details.empty()) {
      r.payload = nlohmann::json{{"timeout", details}};
    }
    Finish(r);
  }

  void Fail(const std::string& error) { FailWithDetails(error, nlohmann::json()); }

  void RequireRebuild(const std::string& element_name,
                      const std::string& reason,
                      const nlohmann::json& reason_detail,
                      const nlohmann::json& extras = nlohmann::json()) {
    auto ranked = std::vector<RankedCandidate>();
    if (const auto* el = FindElementInSpec(spec, element_name)) {
      ranked = RankCandidates(*el, snapshot.interactables);
      nlohmann::json ranked_log = nlohmann::json::array();
      const size_t log_count =
          std::min(ranked.size(), static_cast<size_t>(kMaxRebuildCandidatesLogged));
      for (size_t i = 0; i < log_count; i++) {
        const auto& rc = ranked[i];
        ranked_log.push_back({
            {"element_id", rc.candidate.element_id},
            {"role", rc.candidate.role},
            {"name", rc.candidate.name},
            {"kind", rc.candidate.kind},
            {"risk_tags", rc.candidate.risk_tags},
            {"score_total", rc.score_total},
            {"score_role", rc.score_role},
            {"score_name", rc.score_name},
        });
      }
      Log("info", "rebuild_candidates_ranked",
          {{"element_name", element_name},
           {"candidate_count", snapshot.interactables.size()},
           {"ranked_count", ranked.size()},
           {"ranked", ranked_log}});
    }

    nlohmann::json log_payload{{"element_name", element_name}, {"reason", reason}};
    if (reason_detail.is_object() && !reason_detail.empty()) {
      log_payload["reason_detail"] = reason_detail;
    }
    if (extras.is_object()) {
      for (auto it = extras.begin(); it != extras.end(); ++it) {
        log_payload[it.key()] = it.value();
      }
    }
    Log("warn", "rebuild_enter", std::move(log_payload));

    RebuildRequest rr;
    rr.adapter_id = adapter_id;
    rr.element_name = element_name;
    rr.reason = reason;
    rr.reason_detail = reason_detail;
    rr.candidates = snapshot.interactables;
    if (!ranked.empty()) {
      const size_t rec_count =
          std::min(ranked.size(), static_cast<size_t>(kMaxRebuildRecommendations));
      rr.recommendations.reserve(rec_count);
      for (size_t i = 0; i < rec_count; i++) {
        const auto& rc = ranked[i];
        rr.recommendations.push_back(RebuildRecommendation{
            .candidate = rc.candidate,
            .score_total = rc.score_total,
            .score_role = rc.score_role,
            .score_name = rc.score_name,
        });
      }
    }

    RunResult r;
    r.ok = false;
    r.error = "REBUILD_REQUIRED";
    r.payload = nlohmann::json{
        {"status", "REBUILD"},
        {"rebuild", RebuildWizard{}.ToJson(rr)},
        {"snapshot", snapshot},
    };
    if (extras.is_object()) {
      for (auto it = extras.begin(); it != extras.end(); ++it) {
        r.payload[it.key()] = it.value();
      }
    }
    Finish(r);
  }

  bool IsOriginAllowlisted(const std::string& origin_value) const {
    if (!risk_policy) return false;
    for (const auto& allowed : risk_policy->origin_allowlist) {
      if (allowed == origin_value) return true;
    }
    return false;
  }

  void Start() {
    url = start_url;
    origin = ExtractOriginFromUrl(start_url);
    InitDeadlines();
    Log("info", "adapter_run_start",
        {{"start_url", start_url},
         {"overall_timeout_ms", options.overall_timeout_ms},
         {"step_timeout_ms", options.step_timeout_ms}});
    browser->GetMainFrame()->LoadURL(start_url);
    if (IsOriginAllowlisted(origin)) {
      const auto wait_start = BeginWait("document_ready", {{"url", start_url}});
      WaitReadyState(wait_start);
    } else {
      TakeSnapshot();
    }
  }

  void WaitReadyState(std::chrono::steady_clock::time_point wait_start) {
    const std::string predicate = "document_ready";
    if (IsTimedOut()) {
      LogWaitTimeout(predicate, wait_start);
      FailWithDetails("WAIT_TIMEOUT", MakeTimeoutDetails(predicate, wait_start));
      return;
    }
    if (!devtools) {
      FailWithDetails("devtools unavailable", nlohmann::json());
      return;
    }

    nlohmann::json p;
    p["expression"] = "document.readyState";
    p["returnByValue"] = true;
    p["awaitPromise"] = true;
    auto weak = weak_from_this();
    devtools->Execute(
        "Runtime.evaluate", p,
        [weak, wait_start, predicate](bool ok, const nlohmann::json& payload,
                                      const std::string& error) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (!ok) {
            self->FailWithDetails(error, nlohmann::json());
            return;
          }
          const auto value =
              payload.value("result", nlohmann::json::object()).value("value", "");
          if (value == "interactive" || value == "complete") {
            self->LogWaitOk(predicate, wait_start, {{"state", value}});
            self->TakeSnapshot();
            return;
          }
          PostDelayed(100, [weak, wait_start] {
            if (auto self2 = weak.lock()) {
              self2->WaitReadyState(wait_start);
            }
          });
        });
  }

  void TakeSnapshot() {
    url = browser->GetMainFrame()->GetURL().ToString();
    Log("info", "snapshot_request", {});
    nlohmann::json p;
    p["expression"] = "document.title";
    p["returnByValue"] = true;
    p["awaitPromise"] = true;
    auto weak = weak_from_this();
    devtools->Execute("Runtime.evaluate", p,
                      [weak](bool ok, const nlohmann::json& payload,
                             const std::string& error) {
                        auto self = weak.lock();
                        if (!self) {
                          return;
                        }
                        std::string title;
                        if (ok) {
                          title =
                              payload.value("result", nlohmann::json::object()).value("value", "");
                        } else {
                          self->Log("warn", "snapshot_title_failed", {{"error", error}});
                        }
                        self->TakeSnapshotWithTitle(title);
                      });
  }

  void TakeSnapshotWithTitle(const std::string& title) {
    auto weak = weak_from_this();
    devtools->Execute(
        "Accessibility.getFullAXTree", nlohmann::json::object(),
        [weak, title](bool ok, const nlohmann::json& payload, const std::string& error) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (!ok) {
            self->Fail(error);
            return;
          }
          self->snapshot = bridge::BuildSnapshotFromAxTree(
              self->browser->GetMainFrame()->GetURL().ToString(), title, payload);
          self->snapshot_parts = ComputeFingerprintParts(self->snapshot);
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
      RequireRebuild("primary_action", "origin mismatch",
                     {{"expected_origin", spec.match.origin}, {"actual_origin", snapshot.origin}});
      return;
    }

    if (!UrlMatchesAnyPrefix(snapshot.url, spec.match)) {
      RequireRebuild("primary_action", "url_prefix mismatch",
                     {{"url", snapshot.url}, {"url_prefixes", spec.match.url_prefixes}});
      return;
    }

    nlohmann::json fingerprint_detail;
    if (FingerprintMismatch(&fingerprint_detail)) {
      RequireRebuild("primary_action", "fingerprint mismatch", fingerprint_detail);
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

    ResetStepDeadline(StateTimeoutMs());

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

    int max_attempts = 1;
    int backoff_ms = 0;
    if (tr.retry) {
      max_attempts = std::max(1, tr.retry->max_attempts);
      backoff_ms = std::max(0, tr.retry->backoff_ms);
    }

    ExecuteTransitionAttempt(&tr, element, /*attempt=*/1, max_attempts, backoff_ms);
  }

  void ExecuteTransitionAttempt(const TransitionSpec* tr,
                                const ElementSpec* element,
                                int attempt,
                                int max_attempts,
                                int backoff_ms) {
    if (!tr || !element) {
      Fail("transition/element not available");
      return;
    }

    ResetStepDeadline(TransitionTimeoutMs());
    auto weak = weak_from_this();

    if (tr->on == "click") {
      WaitForElementAndClick(
          *element, [weak, tr, element, attempt, max_attempts, backoff_ms](
                        bool ok, const std::string& reason, const nlohmann::json& timeout) {
            auto self = weak.lock();
            if (!self) {
              return;
            }
            if (!ok) {
              nlohmann::json detail;
              if (reason == "WAIT_TIMEOUT" || reason == "not_found") {
                detail = self->MakeMissingElementDetail(tr->element);
              }
              self->HandleTransitionFailure(tr, element, attempt, max_attempts, backoff_ms, reason,
                                            timeout, detail);
              return;
            }
            self->CheckPostAsserts(tr, element, attempt, max_attempts, backoff_ms);
          });
      return;
    }

    if (tr->on == "type") {
      const auto text = tr->params.value("text", "");
      if (text.empty()) {
        Fail("type transition missing params.text");
        return;
      }
      // Focus first (click), then dispatch key events.
      WaitForElementAndClick(
          *element, [weak, tr, element, attempt, max_attempts, backoff_ms, text](
                        bool ok, const std::string& reason, const nlohmann::json& timeout) {
            auto self = weak.lock();
            if (!self) {
              return;
            }
            if (!ok) {
              nlohmann::json detail;
              if (reason == "WAIT_TIMEOUT" || reason == "not_found") {
                detail = self->MakeMissingElementDetail(tr->element);
              }
              self->HandleTransitionFailure(tr, element, attempt, max_attempts, backoff_ms, reason,
                                            timeout, detail);
              return;
            }
            self->DispatchTypeText(text, /*index=*/0,
                                   [weak, tr, element, attempt, max_attempts, backoff_ms](
                                       bool ok2, const std::string& reason2) {
                                     auto self2 = weak.lock();
                                     if (!self2) {
                                       return;
                                     }
                                     if (!ok2) {
                                       self2->HandleTransitionFailure(tr, element, attempt,
                                                                      max_attempts, backoff_ms,
                                                                      reason2, nlohmann::json(),
                                                                      nlohmann::json());
                                       return;
                                     }
                                     self2->CheckPostAsserts(tr, element, attempt, max_attempts,
                                                             backoff_ms);
                                   });
          });
      return;
    }

    Fail("unsupported transition.on: " + tr->on);
  }

  void HandleTransitionFailure(const TransitionSpec* tr,
                               const ElementSpec* element,
                               int attempt,
                               int max_attempts,
                               int backoff_ms,
                               const std::string& reason,
                               const nlohmann::json& timeout,
                               const nlohmann::json& reason_detail) {
    if (attempt < max_attempts) {
      Log("warn", "transition_retry",
          {{"element", tr ? tr->element : ""},
           {"attempt", attempt},
           {"max_attempts", max_attempts},
           {"backoff_ms", backoff_ms},
           {"reason", reason}});
      auto weak = weak_from_this();
      PostDelayed(backoff_ms, [weak, tr, element, attempt, max_attempts, backoff_ms] {
        if (auto self = weak.lock()) {
          self->ExecuteTransitionAttempt(tr, element, attempt + 1, max_attempts, backoff_ms);
        }
      });
      return;
    }

    nlohmann::json extras;
    if (timeout.is_object() && !timeout.empty()) {
      extras["timeout"] = timeout;
    }
    if (tr) {
      RequireRebuild(tr->element, reason, reason_detail, extras);
    } else {
      FailWithDetails(reason, timeout);
    }
  }

  void TryLocateOnce(const ElementSpec& element,
                     size_t locator_index,
                     std::function<void(bool found, const Rect&, const std::string& reason)> cb) {
    if (locator_index >= element.locators.size()) {
      cb(false, Rect{}, "not_found");
      return;
    }

    const auto& locator = element.locators[locator_index];
    const auto expr = BuildFindRectExpression(locator);

    nlohmann::json p;
    p["expression"] = expr;
    p["returnByValue"] = true;
    p["awaitPromise"] = true;

    Log("info", "locate_attempt", {{"element", element.name}, {"locator_type", locator.type}});

    auto weak = weak_from_this();
    devtools->Execute(
        "Runtime.evaluate", p,
        [weak, &element, locator_index, cb](bool ok, const nlohmann::json& payload,
                                            const std::string& error) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (!ok) {
            cb(false, Rect{}, error);
            return;
          }
          const auto value =
              payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
          const bool found = value.value("ok", false);
          if (!found) {
            self->TryLocateOnce(element, locator_index + 1, cb);
            return;
          }
          const auto rect_j = value.value("rect", nlohmann::json::object());
          const auto rect = ParseRect(rect_j);
          if (!rect) {
            self->TryLocateOnce(element, locator_index + 1, cb);
            return;
          }
          cb(true, *rect, "");
        });
  }

  void PollLocateAndClick(
      const ElementSpec& element,
      const std::string& predicate,
      std::chrono::steady_clock::time_point wait_start,
      std::function<void(bool ok, const std::string& reason, const nlohmann::json& timeout)> cb) {
    url = browser->GetMainFrame()->GetURL().ToString();
    if (IsTimedOut()) {
      LogWaitTimeout(predicate, wait_start);
      cb(false, "WAIT_TIMEOUT", MakeTimeoutDetails(predicate, wait_start));
      return;
    }

    TryLocateOnce(
        element, /*locator_index=*/0,
        [weak = weak_from_this(), &element, predicate, wait_start, cb](
            bool found, const Rect& rect, const std::string& reason) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (found) {
            self->LogWaitOk(predicate, wait_start, {{"element", element.name}});
            self->DispatchClick(rect, [cb](bool ok, const std::string& reason2) {
              cb(ok, reason2, nlohmann::json());
            });
            return;
          }
          if (reason == "not_found") {
            PostDelayed(100, [weak, &element, predicate, wait_start, cb] {
              if (auto self2 = weak.lock()) {
                self2->PollLocateAndClick(element, predicate, wait_start, cb);
              }
            });
            return;
          }
          cb(false, reason, nlohmann::json());
        });
  }

  void WaitForElementAndClick(
      const ElementSpec& element,
      std::function<void(bool ok, const std::string& reason, const nlohmann::json& timeout)> cb) {
    const std::string predicate = "element_exists:" + element.name;
    const auto wait_start = BeginWait(predicate, {{"element", element.name}});
    PollLocateAndClick(element, predicate, wait_start, std::move(cb));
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

    auto weak = weak_from_this();
    devtools->Execute(
        "Input.dispatchMouseEvent", event_params("mouseMoved"),
        [weak, event_params, cb](bool ok, const nlohmann::json&,
                                 const std::string& error) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (!ok) {
            cb(false, error);
            return;
          }
          self->devtools->Execute(
              "Input.dispatchMouseEvent", event_params("mousePressed"),
              [weak, event_params, cb](bool ok2, const nlohmann::json&,
                                       const std::string& error2) {
                auto self2 = weak.lock();
                if (!self2) {
                  return;
                }
                if (!ok2) {
                  cb(false, error2);
                  return;
                }
                self2->devtools->Execute(
                    "Input.dispatchMouseEvent", event_params("mouseReleased"),
                    [weak, cb](bool ok3, const nlohmann::json&,
                               const std::string& error3) {
                      auto self3 = weak.lock();
                      if (!self3) {
                        return;
                      }
                      if (!ok3) {
                        cb(false, error3);
                        return;
                      }
                      self3->Log("info", "action_success", {{"action", "click"}});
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

    auto weak = weak_from_this();
    devtools->Execute(
        "Input.dispatchKeyEvent", p,
        [weak, text, index, cb](bool ok, const nlohmann::json&, const std::string& error) {
          auto self = weak.lock();
          if (!self) {
            return;
          }
          if (!ok) {
            cb(false, error);
            return;
          }
          self->DispatchTypeText(text, index + 1, cb);
        });
  }

  void CheckPostAsserts(const TransitionSpec* tr,
                        const ElementSpec* element,
                        int attempt,
                        int max_attempts,
                        int backoff_ms) {
    if (!tr) {
      Fail("missing transition for post_assert");
      return;
    }
    if (tr->post_assert.empty()) {
      RunState(tr->then_goto);
      return;
    }

    // MVP: support url_contains only.
    for (const auto& a : tr->post_assert) {
      if (a.kind != "url_contains") {
        continue;
      }
      const std::string predicate = "url_contains:" + a.value;
      const auto wait_start = BeginWait(predicate, {{"value", a.value}});
      WaitForUrlContains(
          a.value, wait_start,
          [weak = weak_from_this(), tr, element, attempt, max_attempts, backoff_ms, a](
              bool ok, const nlohmann::json& timeout) {
            auto self = weak.lock();
            if (!self) {
              return;
            }
            if (!ok) {
              const std::string assertion = a.kind + ":" + a.value;
              const auto detail = self->MakeAssertionFailureDetail(assertion);
              self->HandleTransitionFailure(tr, element, attempt, max_attempts, backoff_ms,
                                            "post_assert url_contains timeout", timeout, detail);
              return;
            }
            self->RunState(tr->then_goto);
          });
      return;
    }

    RunState(tr->then_goto);
  }

  void WaitForUrlContains(const std::string& needle,
                          std::chrono::steady_clock::time_point wait_start,
                          std::function<void(bool, const nlohmann::json&)> done) {
    const std::string predicate = "url_contains:" + needle;
    if (IsTimedOut()) {
      LogWaitTimeout(predicate, wait_start);
      done(false, MakeTimeoutDetails(predicate, wait_start));
      return;
    }
    const auto cur = browser->GetMainFrame()->GetURL().ToString();
    url = cur;
    if (UrlContains(cur, needle)) {
      LogWaitOk(predicate, wait_start, {{"value", needle}});
      done(true, nlohmann::json());
      return;
    }
    PostDelayed(100, [weak = weak_from_this(), needle, wait_start, done] {
      if (auto self = weak.lock()) {
        self->WaitForUrlContains(needle, wait_start, done);
      }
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
                         Callback cb,
                         RunOptions options) {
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
  if (options.overall_timeout_ms <= 0) {
    options.overall_timeout_ms = 120000;
  }
  if (options.step_timeout_ms <= 0) {
    options.step_timeout_ms = 15000;
  }
  ctx->store = store_;
  ctx->browser = web_browser_;
  ctx->devtools = devtools_;
  ctx->risk_policy = risk_policy_;
  ctx->adapter_id = adapter_id;
  ctx->start_url = start_url;
  active_ctx_ = ctx;
  ctx->final_cb = [this, cb = std::move(cb)](const RunResult& r) {
    active_ctx_.reset();
    cb(r);
  };
  ctx->options = options;
  ctx->state_id = "";
  ctx->Start();
}

}  // namespace aw::adapters
