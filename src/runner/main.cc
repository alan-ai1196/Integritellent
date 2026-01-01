#include <windows.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/adapter_runtime.h"
#include "adapters/adapter_store.h"
#include "audit/action_log.h"
#include "bridge/devtools_client.h"
#include "bridge/risk_policy.h"
#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_command_line.h"
#include "include/cef_frame.h"
#include "include/cef_task.h"
#include "include/cef_version.h"
#include "nlohmann/json.hpp"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/json.h"

namespace aw::runner {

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
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);

  const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
  char out[48];
  snprintf(out, sizeof(out), "%s-%03lldZ", buf, static_cast<long long>(ms));
  return out;
}

std::string NowIsoUtcForLog() {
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

std::optional<std::wstring> GetArgValue(std::wstring_view arg, std::wstring_view key) {
  const std::wstring prefix = std::wstring(key) + L"=";
  if (arg.rfind(prefix, 0) == 0) {
    return std::wstring(arg.substr(prefix.size()));
  }
  return std::nullopt;
}

struct Args {
  std::optional<std::wstring> run_e2e;
  std::optional<std::wstring> verify_actions;
  std::optional<std::filesystem::path> root;
  std::optional<std::filesystem::path> out_dir;
};

Args ParseArgs(int argc, wchar_t* argv[]) {
  Args out;
  for (int i = 1; i < argc; i++) {
    const std::wstring a = argv[i] ? argv[i] : L"";

    if (a == L"--help" || a == L"-h" || a == L"/?") {
      continue;
    }

    if (a == L"--run-e2e" && i + 1 < argc) {
      out.run_e2e = argv[++i];
      continue;
    }
    if (auto v = GetArgValue(a, L"--run-e2e")) {
      out.run_e2e = *v;
      continue;
    }

    if ((a == L"--verify-actions" || a == L"--verify-actions=") && i + 1 < argc) {
      out.verify_actions = argv[++i];
      continue;
    }
    if (a == L"--verify-actions") {
      out.verify_actions = L"";
      continue;
    }
    if (auto v = GetArgValue(a, L"--verify-actions")) {
      out.verify_actions = *v;
      continue;
    }

    if (a == L"--root" && i + 1 < argc) {
      out.root = std::filesystem::path(argv[++i]);
      continue;
    }
    if (auto v = GetArgValue(a, L"--root")) {
      out.root = std::filesystem::path(*v);
      continue;
    }

    if (a == L"--out-dir" && i + 1 < argc) {
      out.out_dir = std::filesystem::path(argv[++i]);
      continue;
    }
    if (auto v = GetArgValue(a, L"--out-dir")) {
      out.out_dir = std::filesystem::path(*v);
      continue;
    }
  }
  return out;
}

void PrintUsage() {
  printf("Usage:\n");
  printf("  AgenticWorkspaceRunner.exe --run-e2e=demo [--root=PATH] [--out-dir=PATH]\n");
  printf("  AgenticWorkspaceRunner.exe --verify-actions[=PATH]\n");
}

struct VerifyResult {
  bool ok = false;
  std::string error;
};

VerifyResult VerifyActionsFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::in | std::ios::binary);
  if (!in.is_open()) {
    return {.ok = false, .error = "failed to open: " + path.string()};
  }

  struct EventRef {
    std::string kind;
    std::string raw;
  };
  std::vector<EventRef> events;
  std::string line;
  while (std::getline(in, line)) {
    try {
      const auto j = nlohmann::json::parse(line);
      if (!j.is_object()) continue;
      const auto kind = j.value("kind", "");
      if (kind.empty()) continue;
      events.push_back({kind, line});
    } catch (...) {
    }
  }

  const std::vector<std::string> expected = {
      "adapter_run_start", "snapshot", "action_attempt", "action_success",
      "rebuild_enter",     "rebuild_apply", "adapter_run_success",
  };

  size_t pos = 0;
  for (const auto& want : expected) {
    bool found = false;
    for (; pos < events.size(); pos++) {
      if (events[pos].kind == want) {
        found = true;
        pos++;
        break;
      }
    }
    if (!found) {
      return {.ok = false, .error = "missing expected kind: " + want};
    }
  }

  return {.ok = true};
}

bool SetAppDataForRun(const std::filesystem::path& run_root) {
  return _wputenv_s(L"APPDATA", run_root.wstring().c_str()) == 0;
}

std::filesystem::path DefaultOutDir() {
  return aw::util::GetAppDataDir() / "runs";
}

std::filesystem::path MakeRunRoot(const std::filesystem::path& out_dir,
                                  const std::string& tag) {
  const auto stamp = NowIsoUtc();
  const auto pid = GetCurrentProcessId();
  return out_dir / (tag + "_" + stamp + "_" + std::to_string(pid));
}

void InitLogging(const std::filesystem::path& log_path) {
  std::vector<spdlog::sink_ptr> sinks;
  sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
  sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(log_path.string(),
                                                                      /*truncate=*/false));
  auto logger = std::make_shared<spdlog::logger>("aw", sinks.begin(), sinks.end());
  spdlog::set_default_logger(std::move(logger));
  spdlog::set_level(spdlog::level::info);
  spdlog::flush_on(spdlog::level::info);
}

class RunnerCefApp final : public CefApp {
 public:
  void OnBeforeCommandLineProcessing(const CefString& process_type,
                                     CefRefPtr<CefCommandLine> command_line) override {
    if (process_type.empty()) {
      command_line->AppendSwitch("disable-gpu");
      command_line->AppendSwitch("disable-gpu-compositing");
    }
  }

 private:
  IMPLEMENT_REFCOUNTING(RunnerCefApp);
};

HWND CreateHiddenWindow(int width, int height) {
  static const wchar_t kClassName[] = L"AgenticWorkspaceRunnerWindow";

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(WNDCLASSEXW);
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = kClassName;
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowExW(0, kClassName, L"AgenticWorkspace Runner",
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              width, height, nullptr, nullptr, wc.hInstance, nullptr);
  return hwnd;
}

class RunnerClient final : public CefClient, public CefLifeSpanHandler {
 public:
  using OnAfterCreatedFn = std::function<void(CefRefPtr<CefBrowser>)>;
  using OnBeforeCloseFn = std::function<void()>;

  explicit RunnerClient(OnAfterCreatedFn on_created, OnBeforeCloseFn on_close)
      : on_created_(std::move(on_created)), on_close_(std::move(on_close)) {}

  CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }

  void OnAfterCreated(CefRefPtr<CefBrowser> browser) override {
    browser_count_++;
    if (browser_count_ == 1) {
      if (on_created_) on_created_(browser);
      return;
    }
    spdlog::warn("Unexpected popup browser created (count={}), closing", browser_count_);
    if (browser && browser->GetHost()) {
      browser->GetHost()->CloseBrowser(/*force_close=*/true);
    }
  }

  void OnBeforeClose(CefRefPtr<CefBrowser> /*browser*/) override {
    if (browser_count_ > 0) {
      browser_count_--;
    }
    if (browser_count_ == 0 && on_close_) on_close_();
  }

 private:
  OnAfterCreatedFn on_created_;
  OnBeforeCloseFn on_close_;
  int browser_count_ = 0;

  IMPLEMENT_REFCOUNTING(RunnerClient);
};

class E2EDemo final : public std::enable_shared_from_this<E2EDemo> {
 public:
  using ShutdownReadyFn = std::function<void(int exit_code)>;

  E2EDemo(std::filesystem::path run_root,
          std::filesystem::path repo_root,
          ShutdownReadyFn on_shutdown_ready)
      : run_root_(std::move(run_root)),
        repo_root_(std::move(repo_root)),
        on_shutdown_ready_(std::move(on_shutdown_ready)) {}

  int exit_code() const { return exit_code_; }

  void Abort(const std::string& reason) { Finish(false, reason); }

  void Start() {
    const int width = 1200;
    const int height = 800;
    hwnd_ = CreateHiddenWindow(width, height);
    if (!hwnd_) {
      Finish(false, "failed to create hidden window");
      return;
    }

    const auto appdata = aw::util::GetAppDataDir();
    store_ = std::make_shared<adapters::AdapterStore>(appdata / "adapters");

    risk_policy_.origin_allowlist = {"http://localhost:5174", "http://127.0.0.1:5174"};
    risk_policy_.origin_denylist = {
        "https://pay.google.com",
        "https://www.paypal.com",
        "https://checkout.stripe.com",
    };

    client_ = new RunnerClient(
        [self = shared_from_this()](CefRefPtr<CefBrowser> browser) {
          self->OnBrowserCreated(std::move(browser));
        },
        [self = shared_from_this()]() { self->OnBrowserBeforeClose(); });

    CefWindowInfo win_info;
    win_info.SetAsChild(hwnd_, CefRect(0, 0, width, height));

    CefBrowserSettings browser_settings;
    CefBrowserHost::CreateBrowser(win_info, client_, "about:blank", browser_settings,
                                  nullptr, nullptr);
  }

 private:
  void NotifyShutdownReady() {
    if (shutdown_notified_) return;
    shutdown_notified_ = true;
    if (on_shutdown_ready_) on_shutdown_ready_(exit_code_);
  }

  void Finish(bool ok, const std::string& error) {
    if (finished_) return;
    finished_ = true;

    if (!ok) {
      spdlog::error("E2E demo failed: {}", error);
      WriteDiagnostics(error);
      exit_code_ = 1;
    } else {
      spdlog::info("E2E demo success");
      exit_code_ = 0;
    }

    if (browser_) {
      browser_->GetHost()->CloseBrowser(false);
    } else {
      NotifyShutdownReady();
    }
  }

  void OnBrowserBeforeClose() {
    devtools_ = nullptr;
    runtime_.reset();
    store_.reset();
    browser_ = nullptr;
    PostDelayed(0, [self = shared_from_this()]() {
      self->client_ = nullptr;
      if (self->hwnd_ && IsWindow(self->hwnd_)) {
        DestroyWindow(self->hwnd_);
      }
      self->hwnd_ = nullptr;
      self->NotifyShutdownReady();
    });
  }

  void WriteDiagnostics(const std::string& error) {
    try {
      const auto diag = run_root_ / "diagnostics";
      aw::util::EnsureDir(diag);

      const auto appdata = aw::util::GetAppDataDir();
      const auto actions_path = appdata / "logs" / "actions.jsonl";
      const auto app_log_path = appdata / "logs" / "AgenticWorkspaceRunner.log";
      const auto adapter_path = appdata / "adapters" / (adapter_id_ + ".json");

      {
        std::ofstream out(diag / "summary.txt", std::ios::out | std::ios::binary);
        out << "error: " << error << "\n";
        out << "cef_version: " << CEF_VERSION << "\n";
        out << "run_root: " << run_root_.string() << "\n";
        out << "adapter_id: " << adapter_id_ << "\n";
        out << "url_v1: " << url_v1_ << "\n";
          out << "url_v2: " << url_v2_ << "\n";
      }

      {
        std::ifstream in(actions_path, std::ios::in | std::ios::binary);
        std::vector<std::string> lines;
        std::string line;
        while (in.is_open() && std::getline(in, line)) {
          lines.push_back(line);
        }
        const int max_lines = 200;
        const int start = std::max(0, static_cast<int>(lines.size()) - max_lines);
        std::ofstream out(diag / "actions_tail.jsonl", std::ios::out | std::ios::binary);
        for (int i = start; i < static_cast<int>(lines.size()); i++) {
          out << lines[static_cast<size_t>(i)] << "\n";
        }
      }

      std::error_code ec;
      if (std::filesystem::exists(actions_path, ec)) {
        std::filesystem::copy_file(actions_path, diag / "actions.jsonl",
                                   std::filesystem::copy_options::overwrite_existing, ec);
      }
      if (std::filesystem::exists(app_log_path, ec)) {
        std::filesystem::copy_file(app_log_path, diag / "AgenticWorkspaceRunner.log",
                                   std::filesystem::copy_options::overwrite_existing, ec);
      }
      if (std::filesystem::exists(adapter_path, ec)) {
        std::filesystem::copy_file(adapter_path, diag / (adapter_id_ + ".json"),
                                   std::filesystem::copy_options::overwrite_existing, ec);
      }
    } catch (...) {
    }
  }

  void OnBrowserCreated(CefRefPtr<CefBrowser> browser) {
    browser_ = std::move(browser);
    devtools_ = new bridge::DevToolsClient(browser_);
    runtime_ = std::make_shared<adapters::AdapterRuntime>(store_, browser_, devtools_,
                                                          &risk_policy_);
    WaitDevToolsReady(/*attempt=*/0);
  }

  void WaitDevToolsReady(int attempt) {
    if (attempt > 200) {
      Finish(false, "timeout waiting for DevTools");
      return;
    }

    nlohmann::json p;
    p["expression"] = "1+1";
    p["returnByValue"] = true;
    p["awaitPromise"] = true;

    devtools_->Execute("Runtime.evaluate", p,
                       [self = shared_from_this(), attempt](bool ok,
                                                            const nlohmann::json&,
                                                            const std::string& error) {
                         if (!ok) {
                           PostDelayed(50, [self, attempt] {
                             self->WaitDevToolsReady(attempt + 1);
                           });
                           return;
                         }
                         self->RunV1();
                       });
  }

  void RunV1() {
    spdlog::info("Run adapter v1...");
    runtime_->Run(adapter_id_, url_v1_, [self = shared_from_this()](const adapters::RunResult& r) {
      if (!r.ok || r.payload.value("status", "") != "SUCCESS") {
        self->Finish(false, "v1 expected SUCCESS: " + r.error);
        return;
      }
      self->RunV2();
    });
  }

  void RunV2() {
    spdlog::info("Run adapter v2 (expect REBUILD_REQUIRED)...");
    runtime_->Run(adapter_id_, url_v2_, [self = shared_from_this()](const adapters::RunResult& r) {
      if (r.ok || r.error != "REBUILD_REQUIRED") {
        self->Finish(false, "v2 expected REBUILD_REQUIRED, got: " + r.error);
        return;
      }
      self->ApplyRebuild(r.payload);
    });
  }

  static std::optional<nlohmann::json> FindBestCandidate(const nlohmann::json& candidates) {
    if (!candidates.is_array()) {
      return std::nullopt;
    }

    for (const auto& c : candidates) {
      const auto role = c.value("role", "");
      const auto name = c.value("name", "");
      std::string name_lower = name;
      for (auto& ch : name_lower) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
      }
      if (role == "button" && name_lower.find("proceed") != std::string::npos) {
        return std::optional<nlohmann::json>(c);
      }
    }
    for (const auto& c : candidates) {
      if (c.value("role", "") == "button") {
        return std::optional<nlohmann::json>(c);
      }
    }
    if (!candidates.empty()) {
      return std::optional<nlohmann::json>(candidates.at(0));
    }
    return std::nullopt;
  }

  void ApplyRebuild(const nlohmann::json& payload) {
    const auto rebuild = payload.value("rebuild", nlohmann::json::object());
    const auto snapshot = payload.value("snapshot", nlohmann::json::object());
    const auto candidates = rebuild.value("candidates", nlohmann::json::array());

    const auto element_name = rebuild.value("element_name", "");
    const auto origin = snapshot.value("origin", "");
    const auto url = snapshot.value("url", "");
    const auto ax_tree_hash = snapshot.value("ax_tree_hash", "");

    if (element_name.empty() || origin.empty() || url.empty() || ax_tree_hash.empty()) {
      Finish(false, "malformed rebuild payload");
      return;
    }

    const auto chosen = FindBestCandidate(candidates);
    if (!chosen) {
      Finish(false, "no rebuild candidates");
      return;
    }
    const auto chosen_role = chosen->value("role", "");
    const auto chosen_name = chosen->value("name", "");
    if (chosen_role.empty() || chosen_name.empty()) {
      Finish(false, "invalid chosen candidate");
      return;
    }

    std::string load_err;
    auto spec_opt = store_->Load(adapter_id_, &load_err);
    if (!spec_opt) {
      Finish(false, "adapter not found during rebuild: " + load_err);
      return;
    }

    auto spec = std::move(*spec_opt);
    spec.match.origin = origin;
    spec.fingerprint.method = "ax_tree_hash";
    spec.fingerprint.hash = ax_tree_hash;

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
      Finish(false, "element not found in adapter: " + element_name);
      return;
    }

    std::string save_err;
    if (!store_->Save(spec, &save_err)) {
      Finish(false, "failed to save adapter: " + save_err);
      return;
    }

    audit::GlobalActionLog().Append(nlohmann::json{
        {"ts", NowIsoUtcForLog()},
        {"level", "audit"},
        {"kind", "rebuild_apply"},
        {"run_id", "runner"},
        {"origin", origin},
        {"url", url},
        {"adapter_id", adapter_id_},
        {"state_id", ""},
        {"payload",
         {{"element_name", element_name},
          {"role", chosen_role},
          {"name", chosen_name},
          {"new_fingerprint", ax_tree_hash}}}});

    spdlog::info("Applied rebuild: {} -> {} / {}", element_name, chosen_role, chosen_name);

    runtime_->Run(adapter_id_, url_v2_, [self = shared_from_this()](const adapters::RunResult& r) {
      if (!r.ok || r.payload.value("status", "") != "SUCCESS") {
        self->Finish(false, "v2 expected SUCCESS after rebuild: " + r.error);
        return;
      }

      const auto actions_path = aw::util::GetAppDataDir() / "logs" / "actions.jsonl";
      const auto vr = VerifyActionsFile(actions_path);
      if (!vr.ok) {
        self->Finish(false, "log verify failed: " + vr.error);
        return;
      }

      spdlog::info("E2E demo OK (actions={})", actions_path.string());
      self->Finish(true, "");
    });
  }

  std::filesystem::path run_root_;
  std::filesystem::path repo_root_;
  ShutdownReadyFn on_shutdown_ready_;
  HWND hwnd_ = nullptr;
  int exit_code_ = 1;
  bool finished_ = false;
  bool shutdown_notified_ = false;

  const std::string adapter_id_ = "demo-site";
  const std::string url_v1_ = "http://localhost:5174/?v=v1";
  const std::string url_v2_ = "http://localhost:5174/?v=v2";

  CefRefPtr<RunnerClient> client_;
  CefRefPtr<CefBrowser> browser_;
  CefRefPtr<bridge::DevToolsClient> devtools_;
  std::shared_ptr<adapters::AdapterStore> store_;
  std::shared_ptr<adapters::AdapterRuntime> runtime_;
  bridge::RiskPolicy risk_policy_;
};

}

int wmain(int argc, wchar_t* argv[]) {
  CefMainArgs main_args(GetModuleHandleW(nullptr));
  CefRefPtr<CefApp> app(new aw::runner::RunnerCefApp());

  const int sub_exit_code = CefExecuteProcess(main_args, app, nullptr);
  if (sub_exit_code >= 0) {
    return sub_exit_code;
  }

  const auto args = aw::runner::ParseArgs(argc, argv);
  if (!args.run_e2e && !args.verify_actions) {
    aw::runner::PrintUsage();
    return 2;
  }

  if (args.verify_actions) {
    std::filesystem::path path;
    if (!args.verify_actions->empty()) {
      path = std::filesystem::path(*args.verify_actions);
    } else {
      path = aw::util::GetAppDataDir() / "logs" / "actions.jsonl";
    }
    const auto r = aw::runner::VerifyActionsFile(path);
    if (!r.ok) {
      printf("FAIL: %s\n", r.error.c_str());
      return 1;
    }
    printf("OK: %s\n", path.string().c_str());
    return 0;
  }

  if (args.run_e2e && *args.run_e2e != L"demo") {
    aw::runner::PrintUsage();
    return 2;
  }

  const auto repo_root = args.root.value_or(std::filesystem::current_path());
  const auto out_dir = args.out_dir.value_or(aw::runner::DefaultOutDir());
  const auto run_root = aw::runner::MakeRunRoot(out_dir, "e2e_demo");

  try {
    aw::util::EnsureDir(run_root);
  } catch (const std::exception& e) {
    printf("failed to create out dir: %s\n", e.what());
    return 1;
  }

  if (!aw::runner::SetAppDataForRun(run_root)) {
    printf("failed to set APPDATA\n");
    return 1;
  }

  const auto log_dir = aw::util::GetAppDataDir() / "logs";
  aw::util::EnsureDir(log_dir);
  const auto log_path = log_dir / "AgenticWorkspaceRunner.log";
  aw::runner::InitLogging(log_path);

  spdlog::info("E2E demo start");
  spdlog::info("Repo root: {}", repo_root.string());
  spdlog::info("Run dir:   {}", run_root.string());
  spdlog::info("CEF:       {}", CEF_VERSION);

  CefSettings settings;
  settings.no_sandbox = 1;
  settings.windowless_rendering_enabled = 0;
  settings.command_line_args_disabled = 0;
  settings.multi_threaded_message_loop = 1;

  try {
    const auto exe_dir = aw::util::GetExeDir();
    CefString(&settings.resources_dir_path) = exe_dir.wstring();
    const auto locales_dir = exe_dir / "locales";
    if (std::filesystem::exists(locales_dir)) {
      CefString(&settings.locales_dir_path) = locales_dir.wstring();
    }
  } catch (...) {
  }

  const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
  aw::util::EnsureDir(cache_dir);
  CefString(&settings.cache_path) = cache_dir.wstring();

  if (!CefInitialize(main_args, settings, app, nullptr)) {
    spdlog::error("CefInitialize failed");
    return 1;
  }

  std::mutex done_mutex;
  std::condition_variable done_cv;
  bool done = false;
  int exit_code = 1;

  auto demo = std::make_shared<aw::runner::E2EDemo>(
      run_root, repo_root, [&](int code) {
        std::lock_guard<std::mutex> lock(done_mutex);
        exit_code = code;
        done = true;
        done_cv.notify_one();
      });

  CefPostTask(TID_UI, new aw::runner::LambdaTask([demo]() { demo->Start(); }));

  {
    std::unique_lock<std::mutex> lock(done_mutex);
    const auto timeout = std::chrono::seconds(60);
    if (!done_cv.wait_for(lock, timeout, [&]() { return done; })) {
      lock.unlock();
      spdlog::error("E2E demo timed out after {}s", timeout.count());
      CefPostTask(TID_UI, new aw::runner::LambdaTask([demo]() { demo->Abort("timeout"); }));
      lock.lock();
      done_cv.wait_for(lock, std::chrono::seconds(30), [&]() { return done; });
      if (!done) {
        spdlog::error("E2E demo abort did not complete");
        exit_code = 1;
      }
    }
  }

  CefShutdown();

  if (exit_code == 0) {
    printf("E2E OK: %s\n", run_root.string().c_str());
  } else {
    printf("E2E FAIL: %s\n", run_root.string().c_str());
  }
  return exit_code;
}
