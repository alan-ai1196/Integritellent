#pragma once

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace aw
{
  class MainWindow;
  namespace shell_api
  {
    class ITaskRunner;
  }
  namespace store
  {
    class StoreWorker;
  }

  namespace app
  {

    struct OfflineCacheRequest
    {
      std::string workspace_id;
      std::string tab_id;
      std::string pane_id;
      std::string url;
      std::string reason;
      bool capture_scroll = true;
      bool capture_mhtml = true;
      bool capture_screenshot = true;
      int max_mhtml_mb = 50;
    };

    class OfflineCacheManager
    {
    public:
      OfflineCacheManager(MainWindow *main_window,
                          std::shared_ptr<store::StoreWorker> worker,
                          std::shared_ptr<shell_api::ITaskRunner> task_runner);
      ~OfflineCacheManager();

      OfflineCacheManager(const OfflineCacheManager &) = delete;
      OfflineCacheManager &operator=(const OfflineCacheManager &) = delete;

      std::string Enqueue(const OfflineCacheRequest &req);
      bool Cancel(const std::string &op_id);
      void Shutdown();

    private:
      struct Task;
      void StartNextLocked();
      void FinishTask(const std::string &op_id);

      MainWindow *main_window_ = nullptr;
      std::shared_ptr<store::StoreWorker> worker_;
      std::shared_ptr<shell_api::ITaskRunner> task_runner_;
      std::mutex mu_;
      std::deque<std::shared_ptr<Task>> queue_;
      std::unordered_map<std::string, std::weak_ptr<Task>> tasks_;
      std::shared_ptr<Task> active_;
      bool shutting_down_ = false;
      // Shared with each Task's detached writer threads; once set, no further
      // work may be posted to the UI task runner (CefPostTask after
      // CefShutdown() is undefined behaviour).
      std::shared_ptr<std::atomic<bool>> stop_flag_ =
          std::make_shared<std::atomic<bool>>(false);
    };

  } // namespace app

} // namespace aw
