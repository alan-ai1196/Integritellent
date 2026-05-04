#include "cef-shell/offline_cache_manager.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <thread>
#include <vector>

#include "cef-shell/win/main_window.h"
#include "include/cef_parser.h"
#include "shell_api/devtools_host.h"
#include "shell_api/task_runner.h"
#include "spdlog/spdlog.h"
#include "store/store_api.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw::app
{
  namespace
  {
    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string NowIsoUtc()
    {
      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);
      std::tm tm{};
      aw::util::UtcTime(now_t, &tm);
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
    }

    void PostToUi(const std::shared_ptr<shell_api::ITaskRunner> &task_runner,
                  std::function<void()> fn)
    {
      if (task_runner)
      {
        task_runner->Post(std::move(fn));
      }
    }

    void PostDelayedToUi(const std::shared_ptr<shell_api::ITaskRunner> &task_runner,
                         int delay_ms,
                         std::function<void()> fn)
    {
      if (task_runner)
      {
        task_runner->PostDelayed(std::chrono::milliseconds(delay_ms), std::move(fn));
      }
    }

    bool WriteBytes(const std::filesystem::path &path,
                    const std::vector<uint8_t> &data,
                    std::string *error)
    {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to open output file";
        return false;
      }
      out.write(reinterpret_cast<const char *>(data.data()),
                static_cast<std::streamsize>(data.size()));
      if (!out.good())
      {
        if (error)
          *error = "failed to write output file";
        return false;
      }
      return true;
    }

    bool WriteText(const std::filesystem::path &path,
                   const std::string &data,
                   std::string *error)
    {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to open output file";
        return false;
      }
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      if (!out.good())
      {
        if (error)
          *error = "failed to write output file";
        return false;
      }
      return true;
    }

    bool WriteBytesAtomic(const std::filesystem::path &path,
                          const std::vector<uint8_t> &data,
                          std::string *error)
    {
      const auto tmp = path.string() + ".tmp";
      const auto tmp_path = std::filesystem::path(tmp);
      if (!WriteBytes(tmp_path, data, error))
      {
        return false;
      }
      std::error_code ec;
      std::filesystem::rename(tmp_path, path, ec);
      if (ec)
      {
        if (error)
          *error = "failed to rename temp file: " + ec.message();
        return false;
      }
      return true;
    }

    bool WriteTextAtomic(const std::filesystem::path &path,
                         const std::string &data,
                         std::string *error)
    {
      const auto tmp = path.string() + ".tmp";
      const auto tmp_path = std::filesystem::path(tmp);
      if (!WriteText(tmp_path, data, error))
      {
        return false;
      }
      std::error_code ec;
      std::filesystem::rename(tmp_path, path, ec);
      if (ec)
      {
        if (error)
          *error = "failed to rename temp file: " + ec.message();
        return false;
      }
      return true;
    }

    std::string BuildRelPath(const std::string &tab_id, const char *ext)
    {
      return std::string("offline/") + tab_id + ext;
    }

  } // namespace

  struct OfflineCacheManager::Task : public std::enable_shared_from_this<Task>
  {
    OfflineCacheManager *owner = nullptr;
    MainWindow *main_window = nullptr;
    std::shared_ptr<store::StoreWorker> worker;
    std::shared_ptr<shell_api::ITaskRunner> task_runner;
    OfflineCacheRequest params;
    std::string op_id;

    std::atomic<bool> canceled{false};
    std::atomic<bool> finished{false};

    int64_t started_at_ms = 0;
    int total_timeout_ms = 30000;
    int mhtml_timeout_ms = 20000;
    int screenshot_timeout_ms = 10000;
    int scroll_timeout_ms = 5000;

    std::optional<nlohmann::json> scroll_state;
    std::string page_title;
    std::string mhtml_data;
    std::vector<uint8_t> screenshot_bytes;
    std::shared_ptr<shell_api::IDevtoolsHost> devtools;

    bool mhtml_ok = false;
    bool screenshot_ok = false;
    bool scroll_ok = false;
    std::string error_code;
    std::string error_message;

    void Start()
    {
      started_at_ms = NowUnixMs();
      if (!main_window || !worker)
      {
        Fail("NO_CONTEXT", "offline cache unavailable", 500);
        return;
      }
      if (params.pane_id.empty())
      {
        Fail("PANE_MISSING", "pane_id required", 400);
        return;
      }
      if (!main_window->live_manager())
      {
        Fail("LIVE_UNAVAILABLE", "live pane not attached", 409);
        return;
      }
      const auto state = main_window->live_manager()->GetState(params.pane_id);
      if (!state || !state->attached)
      {
        Fail("LIVE_UNAVAILABLE", "live pane not attached", 409);
        return;
      }
      if (state->tab_id != params.tab_id)
      {
        Fail("TAB_NOT_LIVE", "tab is not the active live pane", 409);
        return;
      }
      devtools = main_window->live_manager()->GetDevTools(params.pane_id);
      if (!state->title.empty())
      {
        page_title = state->title;
      }

      spdlog::info("OfflineCache start op_id={} workspace_id={} tab_id={} reason={}",
                   op_id, params.workspace_id, params.tab_id, params.reason);
      main_window->op_manager().UpdateMessage(op_id, "Capturing scroll...");
      ScheduleTotalTimeout();
      CaptureScroll();
    }

    void Cancel()
    {
      canceled.store(true);
      if (!finished.load())
      {
        Fail("CANCELED", "offline cache canceled", 499);
      }
    }

    void ScheduleTotalTimeout()
    {
      auto weak = weak_from_this();
      PostDelayedToUi(task_runner, total_timeout_ms, [weak]()
                      {
                        auto self = weak.lock();
                        if (!self || self->finished.load())
                        {
                          return;
                        }
                        self->Fail("TIMEOUT", "offline cache timed out", 504);
                      });
    }

    void CaptureScroll()
    {
      if (finished.load() || canceled.load())
      {
        return;
      }
      if (!params.capture_scroll)
      {
        CaptureScreenshot();
        return;
      }
      if (!devtools)
      {
        scroll_ok = false;
        CaptureScreenshot();
        return;
      }

      nlohmann::json p;
      p["expression"] =
          "({x: window.scrollX, y: window.scrollY, h: document.documentElement.scrollHeight, "
          "vh: window.innerHeight, t: document.title})";
      p["returnByValue"] = true;
      p["awaitPromise"] = true;

      auto done = std::make_shared<bool>(false);
      auto weak = weak_from_this();
      PostDelayedToUi(task_runner, scroll_timeout_ms, [weak, done]()
                      {
                        auto self = weak.lock();
                        if (!self || self->finished.load() || *done)
                        {
                          return;
                        }
                        *done = true;
                        self->scroll_ok = false;
                        self->CaptureScreenshot();
                      });
      devtools->Execute(
          "Runtime.evaluate", p,
          [weak, done](bool ok, const nlohmann::json &payload, const std::string &error)
          {
        auto self = weak.lock();
        if (!self || self->finished.load() || *done) {
          return;
        }
        *done = true;
        if (!ok) {
          self->scroll_ok = false;
          self->error_code = "SCROLL_CAPTURE_FAILED";
          self->error_message = error;
          self->CaptureScreenshot();
          return;
        }
        const auto value =
            payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
        if (!value.is_object()) {
          self->scroll_ok = false;
          self->error_code = "SCROLL_CAPTURE_FAILED";
          self->error_message = "scroll payload invalid";
          self->CaptureScreenshot();
          return;
        }
        const double x = value.value("x", 0.0);
        const double y = value.value("y", 0.0);
        const double h = value.value("h", 0.0);
        const double vh = value.value("vh", 0.0);
        const std::string title = value.value("t", "");
        if (!title.empty()) {
          self->page_title = title;
        }
        double ratio = 0.0;
        const double denom = std::max(1.0, h - vh);
        ratio = std::clamp(y / denom, 0.0, 1.0);
        nlohmann::json scroll;
        scroll["x"] = x;
        scroll["y"] = y;
        scroll["ratio"] = ratio;
        scroll["ts_utc"] = NowIsoUtc();
        self->scroll_state = scroll;
        self->scroll_ok = true;
        self->CaptureScreenshot();
      });
    }

    void CaptureScreenshot()
    {
      if (finished.load() || canceled.load())
      {
        return;
      }
      if (!params.capture_screenshot)
      {
        CaptureMhtml();
        return;
      }
      main_window->op_manager().UpdateMessage(op_id, "Capturing screenshot...");
      if (!devtools)
      {
        screenshot_ok = false;
        CaptureMhtml();
        return;
      }

      nlohmann::json p;
      p["format"] = "png";
      p["fromSurface"] = true;

      auto done = std::make_shared<bool>(false);
      auto weak = weak_from_this();
      PostDelayedToUi(task_runner, screenshot_timeout_ms, [weak, done]()
                      {
                        auto self = weak.lock();
                        if (!self || self->finished.load() || *done)
                        {
                          return;
                        }
                        *done = true;
                        self->screenshot_ok = false;
                        self->error_code = "SCREENSHOT_TIMEOUT";
                        self->error_message = "screenshot capture timed out";
                        self->CaptureMhtml();
                      });
      devtools->Execute(
          "Page.captureScreenshot", p,
          [weak, done](bool ok, const nlohmann::json &payload, const std::string &error)
          {
        auto self = weak.lock();
        if (!self || self->finished.load() || *done) {
          return;
        }
        *done = true;
        if (!ok) {
          self->screenshot_ok = false;
          self->error_code = "SCREENSHOT_CAPTURE_FAILED";
          self->error_message = error;
          self->CaptureMhtml();
          return;
        }
        const auto data = payload.value("data", "");
        if (data.empty()) {
          self->screenshot_ok = false;
          self->error_code = "SCREENSHOT_CAPTURE_FAILED";
          self->error_message = "screenshot payload missing";
          self->CaptureMhtml();
          return;
        }
        auto decoded = CefBase64Decode(data);
        if (!decoded) {
          self->screenshot_ok = false;
          self->error_code = "SCREENSHOT_CAPTURE_FAILED";
          self->error_message = "screenshot decode failed";
          self->CaptureMhtml();
          return;
        }
        const auto size = decoded->GetSize();
        self->screenshot_bytes.resize(size);
        decoded->GetData(self->screenshot_bytes.data(), size, 0);
        self->screenshot_ok = true;
        self->CaptureMhtml();
      });
    }

    void CaptureMhtml()
    {
      if (finished.load() || canceled.load())
      {
        return;
      }
      if (!params.capture_mhtml)
      {
        WriteArtifacts();
        return;
      }
      main_window->op_manager().UpdateMessage(op_id, "Capturing MHTML...");
      if (!devtools)
      {
        mhtml_ok = false;
        error_code = "MHTML_CAPTURE_FAILED";
        error_message = "devtools unavailable";
        WriteArtifacts();
        return;
      }

      nlohmann::json p;
      p["format"] = "mhtml";

      auto done = std::make_shared<bool>(false);
      auto weak = weak_from_this();
      PostDelayedToUi(task_runner, mhtml_timeout_ms, [weak, done]()
                      {
                        auto self = weak.lock();
                        if (!self || self->finished.load() || *done)
                        {
                          return;
                        }
                        *done = true;
                        self->mhtml_ok = false;
                        self->error_code = "MHTML_TIMEOUT";
                        self->error_message = "mhtml capture timed out";
                        self->WriteArtifacts();
                      });
      devtools->Execute(
          "Page.captureSnapshot", p,
          [weak, done](bool ok, const nlohmann::json &payload, const std::string &error)
          {
        auto self = weak.lock();
        if (!self || self->finished.load() || *done) {
          return;
        }
        *done = true;
        if (!ok) {
          self->mhtml_ok = false;
          self->error_code = "MHTML_CAPTURE_FAILED";
          self->error_message = error;
          self->WriteArtifacts();
          return;
        }
        const auto data = payload.value("data", "");
        if (data.empty()) {
          self->mhtml_ok = false;
          self->error_code = "MHTML_CAPTURE_FAILED";
          self->error_message = "mhtml payload missing";
          self->WriteArtifacts();
          return;
        }
        self->mhtml_data = data;
        self->mhtml_ok = true;
        self->WriteArtifacts();
      });
    }

    void WriteArtifacts()
    {
      if (finished.load() || canceled.load())
      {
        return;
      }
      main_window->op_manager().UpdateMessage(op_id, "Writing offline artifacts...");
      const auto workspace_root = util::GetWorkspaceRootPath(params.workspace_id);
      const auto offline_dir = util::GetWorkspaceOfflineDir(params.workspace_id);
      const auto mhtml_rel = BuildRelPath(params.tab_id, ".mhtml");
      const auto screenshot_rel = BuildRelPath(params.tab_id, ".png");
      const auto mhtml_path = workspace_root / util::Utf8ToPath(mhtml_rel);
      const auto screenshot_path = workspace_root / util::Utf8ToPath(screenshot_rel);

      std::thread([weak = weak_from_this(),
                   workspace_root,
                   offline_dir,
                   mhtml_rel,
                   screenshot_rel,
                   mhtml_path,
                   screenshot_path]() mutable
                  {
        auto self = weak.lock();
        if (!self || self->finished.load() || self->canceled.load()) {
          return;
        }
        std::string write_err;
        try {
          util::EnsureDir(offline_dir);
        } catch (const std::exception& e) {
          write_err = e.what();
        }
        if (write_err.empty() && self->screenshot_ok) {
          if (!WriteBytesAtomic(screenshot_path, self->screenshot_bytes, &write_err)) {
            self->screenshot_ok = false;
            if (self->error_code.empty()) {
              self->error_code = "SCREENSHOT_WRITE_FAILED";
              self->error_message = write_err;
            }
          }
        }
        if (write_err.empty() && self->mhtml_ok) {
          const size_t max_bytes =
              static_cast<size_t>(std::max(1, self->params.max_mhtml_mb)) * 1024 * 1024;
          if (self->mhtml_data.size() > max_bytes) {
            self->mhtml_ok = false;
            self->error_code = "TOO_LARGE";
            self->error_message = "mhtml exceeds size cap";
            spdlog::warn("OfflineCache mhtml too large op_id={} size_bytes={} cap_bytes={}",
                         self->op_id, self->mhtml_data.size(), max_bytes);
          } else if (!WriteTextAtomic(mhtml_path, self->mhtml_data, &write_err)) {
            self->mhtml_ok = false;
            if (self->error_code.empty()) {
              self->error_code = "MHTML_WRITE_FAILED";
              self->error_message = write_err;
            }
          }
        }

        spdlog::info(
            "OfflineCache artifacts op_id={} mhtml_rel={} screenshot_rel={} mhtml_ok={} "
            "screenshot_ok={}",
            self->op_id, mhtml_rel, screenshot_rel, self->mhtml_ok ? "true" : "false",
            self->screenshot_ok ? "true" : "false");

        if (auto self2 = weak.lock())
        {
          PostToUi(self2->task_runner,
                   [weak,
                    workspace_root,
                    offline_dir,
                    mhtml_rel,
                    screenshot_rel,
                    mhtml_path,
                    screenshot_path]() mutable
                   {
                     auto self3 = weak.lock();
                     if (!self3 || self3->finished.load())
                     {
                       return;
                     }
                     self3->UpdateDb(mhtml_rel, screenshot_rel);
                   });
        }
      }).detach();
    }

    void UpdateDb(const std::string &mhtml_rel,
                  const std::string &screenshot_rel)
    {
      if (finished.load() || canceled.load())
      {
        return;
      }
      const bool offline_ready = mhtml_ok;
      const std::string resume_state = offline_ready ? "offline_ready" : "offline_unavailable";
      const std::string ts_utc = NowIsoUtc();
      const int64_t size_bytes =
          mhtml_ok ? static_cast<int64_t>(mhtml_data.size()) : 0;
      const std::string digest = mhtml_ok ? util::Sha256Hex(mhtml_data) : "";

      nlohmann::json artifacts = nlohmann::json::object();
      artifacts["mhtml_relpath"] = mhtml_ok ? nlohmann::json(mhtml_rel) : nlohmann::json(nullptr);
      artifacts["screenshot_relpath"] =
          screenshot_ok ? nlohmann::json(screenshot_rel) : nlohmann::json(nullptr);
      artifacts["artifact_ts_utc"] = ts_utc;
      artifacts["size_bytes"] = size_bytes;
      artifacts["digest"] = digest;
      if (!error_code.empty())
      {
        artifacts["last_error_code"] = error_code;
      }
      if (!error_message.empty())
      {
        artifacts["last_error_message"] = error_message;
      }

      if (!scroll_ok)
      {
        if (error_code.empty())
        {
          artifacts["last_error_code"] = "SCROLL_CAPTURE_FAILED";
        }
      }

      const auto scroll_payload = scroll_state;
      const auto title = page_title;
      const auto url = params.url;
      const auto pane_id = params.pane_id;
      auto worker_copy = worker;
      auto weak = weak_from_this();
      std::thread([weak,
                   worker_copy,
                   pane_id,
                   resume_state,
                   scroll_payload,
                   artifacts,
                   title,
                   url]() mutable
                  {
        bool ok = false;
        std::string err_msg;
        try {
          auto resp = worker_copy->Post([pane_id,
                                          resume_state,
                                          scroll_payload,
                                          artifacts,
                                          title,
                                          url](store::StoreApi& api) {
            std::string inner_err;
            if (pane_id.empty()) {
              return std::make_pair(false, std::string("pane_id required"));
            }
            auto node = api.GetDesktopNode(pane_id, &inner_err);
            if (!node || node->node_type != "pane") {
              if (inner_err.empty()) {
                inner_err = "pane node not found";
              }
              return std::make_pair(false, inner_err);
            }
            node->resume_state = resume_state;
            if (scroll_payload.has_value()) {
              node->last_scroll_json = aw::util::DumpCanonical(scroll_payload.value());
            }
            node->offline_artifacts_json = aw::util::DumpCanonical(artifacts);
            if (!title.empty()) {
              node->title = title;
            }
            if (!url.empty()) {
              node->url = url;
            }
            node->updated_at_ms = NowUnixMs();
            if (!api.UpsertDesktopNodeRow(*node, &inner_err)) {
              return std::make_pair(false,
                                    inner_err.empty() ? "UpsertDesktopNodeRow failed"
                                                      : inner_err);
            }
            return std::make_pair(true, std::string());
          });
          const auto result = resp.get();
          ok = result.first;
          err_msg = result.second;
        } catch (const std::exception& e) {
          ok = false;
          err_msg = e.what();
        }

        if (auto self = weak.lock())
        {
          PostToUi(self->task_runner, [weak, ok, err_msg, resume_state]()
                   {
                     auto self2 = weak.lock();
                     if (!self2 || self2->finished.load())
                     {
                       return;
                     }
                     if (!self2->main_window)
                     {
                       self2->Finish();
                       return;
                     }
                     nlohmann::json details = nlohmann::json::object();
                     if (!self2->error_code.empty())
                     {
                       details["error_code"] = self2->error_code;
                     }
                     if (!self2->error_message.empty())
                     {
                       details["error_message"] = self2->error_message;
                     }
                     details["mhtml_ok"] = self2->mhtml_ok;
                     details["screenshot_ok"] = self2->screenshot_ok;
                     details["scroll_ok"] = self2->scroll_ok;

                     if (ok && resume_state == "offline_ready")
                     {
                       self2->main_window->op_manager().Succeed(self2->op_id,
                                                                "Offline cache ready",
                                                                details);
                     }
                     else if (ok)
                     {
                       self2->main_window->op_manager().Fail(
                           self2->op_id,
                           422,
                           err_msg.empty() ? "offline unavailable" : err_msg,
                           "Offline cache unavailable",
                           details);
                     }
                     else
                     {
                       self2->main_window->op_manager().Fail(
                           self2->op_id,
                           500,
                           err_msg.empty() ? "update failed" : err_msg,
                           "Offline cache failed",
                           details);
                     }
                     self2->Finish();
                   });
        }
      }).detach();
    }

    void Fail(const std::string &code, const std::string &message, int status_code)
    {
      if (finished.load())
      {
        return;
      }
      finished.store(true);
      error_code = code;
      error_message = message;
      if (main_window)
      {
        main_window->op_manager().Fail(op_id, status_code, message, "Offline cache failed",
                                       {{"error_code", code}});
      }
      spdlog::warn("OfflineCache failed op_id={} code={} error={}", op_id, code, message);
      if (owner)
      {
        owner->FinishTask(op_id);
      }
    }

    void Finish()
    {
      if (finished.load())
      {
        return;
      }
      finished.store(true);
      spdlog::info("OfflineCache completed op_id={} tab_id={} mhtml_ok={} screenshot_ok={}",
                   op_id, params.tab_id, mhtml_ok ? "true" : "false",
                   screenshot_ok ? "true" : "false");
      if (owner)
      {
        owner->FinishTask(op_id);
      }
    }
  };

  OfflineCacheManager::OfflineCacheManager(MainWindow *main_window,
                                           std::shared_ptr<store::StoreWorker> worker,
                                           std::shared_ptr<shell_api::ITaskRunner> task_runner)
      : main_window_(main_window),
        worker_(std::move(worker)),
        task_runner_(std::move(task_runner)) {}

  OfflineCacheManager::~OfflineCacheManager()
  {
    Shutdown();
  }

  std::string OfflineCacheManager::Enqueue(const OfflineCacheRequest &req)
  {
    if (shutting_down_)
    {
      if (main_window_)
      {
        const auto op_id =
            main_window_->op_manager().Start("offline_cache", "Offline cache unavailable");
        main_window_->op_manager().Fail(op_id, 409, "offline cache shutting down",
                                        "Offline cache failed");
        return op_id;
      }
      return std::string();
    }
    nlohmann::json details;
    details["workspace_id"] = req.workspace_id;
    details["tab_id"] = req.tab_id;
    details["reason"] = req.reason;
    details["capture_mhtml"] = req.capture_mhtml;
    details["capture_screenshot"] = req.capture_screenshot;
    details["capture_scroll"] = req.capture_scroll;
    details["max_mhtml_mb"] = req.max_mhtml_mb;
    const auto op_id = main_window_->op_manager().Start("offline_cache",
                                                        "Offline cache queued",
                                                        details);

    auto task = std::make_shared<Task>();
    task->owner = this;
    task->main_window = main_window_;
    task->worker = worker_;
    task->task_runner = task_runner_;
    task->params = req;
    task->op_id = op_id;

    {
      std::lock_guard<std::mutex> lock(mu_);
      queue_.push_back(task);
      tasks_[op_id] = task;
      if (!active_)
      {
        StartNextLocked();
      }
    }
    return op_id;
  }

  bool OfflineCacheManager::Cancel(const std::string &op_id)
  {
    std::shared_ptr<Task> target;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (active_ && active_->op_id == op_id)
      {
        target = active_;
      }
      else
      {
        for (auto it = queue_.begin(); it != queue_.end(); ++it)
        {
          if ((*it)->op_id == op_id)
          {
            target = *it;
            queue_.erase(it);
            break;
          }
        }
      }
    }
    if (!target)
    {
      return false;
    }
    target->Cancel();
    return true;
  }

  void OfflineCacheManager::Shutdown()
  {
    std::vector<std::shared_ptr<Task>> pending;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (shutting_down_)
      {
        return;
      }
      shutting_down_ = true;
      if (active_)
      {
        pending.push_back(active_);
        active_.reset();
      }
      for (const auto &task : queue_)
      {
        pending.push_back(task);
      }
      queue_.clear();
      tasks_.clear();
    }
    for (const auto &task : pending)
    {
      task->owner = nullptr;
      task->main_window = nullptr;
      task->Cancel();
    }
  }

  void OfflineCacheManager::StartNextLocked()
  {
    if (shutting_down_ || active_ || queue_.empty())
    {
      return;
    }
    active_ = queue_.front();
    queue_.pop_front();
    auto task = active_;
    PostToUi(task_runner_, [task]()
             { task->Start(); });
  }

  void OfflineCacheManager::FinishTask(const std::string &op_id)
  {
    std::lock_guard<std::mutex> lock(mu_);
    tasks_.erase(op_id);
    if (active_ && active_->op_id == op_id)
    {
      active_.reset();
      StartNextLocked();
    }
  }

} // namespace aw::app
