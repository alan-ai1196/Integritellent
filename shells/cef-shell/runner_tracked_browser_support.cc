#include "cef-shell/runner_tracked_browser_support.h"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <utility>

#include "include/cef_task.h"
#include "spdlog/spdlog.h"

namespace aw::runner
{
  namespace
  {
    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };
  } // namespace

BrowserTracker::BrowserTracker(bool enable_devtools_client)
    : enable_devtools(enable_devtools_client)
{
}

void BrowserTracker::ResetLoad()
{
  std::lock_guard<std::mutex> lock(mu);
  loaded = false;
}

void BrowserTracker::OnCreated(CefRefPtr<CefBrowser> b)
{
  std::lock_guard<std::mutex> lock(mu);
  browser = b;
  if (enable_devtools)
  {
    devtools = new aw::bridge::DevToolsClient(b);
  }
  created = true;
  cv.notify_all();
}

void BrowserTracker::OnClosed()
{
  std::lock_guard<std::mutex> lock(mu);
  if (devtools)
  {
    devtools->Detach();
  }
  browser = nullptr;
  devtools = nullptr;
  closed = true;
  cv.notify_all();
}

void BrowserTracker::OnLoad(bool is_loading)
{
  if (is_loading)
  {
    return;
  }
  std::lock_guard<std::mutex> lock(mu);
  loaded = true;
  cv.notify_all();
}

void BrowserTracker::OnTitle(const std::string &value)
{
  std::lock_guard<std::mutex> lock(mu);
  title = value;
  cv.notify_all();
}

bool BrowserTracker::WaitForCreated(int timeout_ms)
{
  std::unique_lock<std::mutex> lock(mu);
  return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [&]()
                     { return created; });
}

bool BrowserTracker::WaitForLoaded(int timeout_ms)
{
  std::unique_lock<std::mutex> lock(mu);
  return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [&]()
                     { return loaded; });
}

bool BrowserTracker::WaitForClosed(int timeout_ms)
{
  std::unique_lock<std::mutex> lock(mu);
  return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [&]()
                     { return closed; });
}

bool BrowserTracker::WaitForTitle(const std::string &expected, int timeout_ms)
{
  std::unique_lock<std::mutex> lock(mu);
  return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [&]()
                     { return title == expected; });
}

CefRefPtr<CefBrowser> BrowserTracker::browser_copy()
{
  std::lock_guard<std::mutex> lock(mu);
  return browser;
}

CefRefPtr<aw::bridge::DevToolsClient> BrowserTracker::devtools_copy()
{
  std::lock_guard<std::mutex> lock(mu);
  return devtools;
}

void BrowserTracker::ReleaseRefs()
{
  std::lock_guard<std::mutex> lock(mu);
  browser = nullptr;
  devtools = nullptr;
}

bool IsHttpUrl(const std::string &url)
{
  CefURLParts parts;
  if (!CefParseURL(url, parts))
  {
    return false;
  }
  const auto scheme = CefString(&parts.scheme).ToString();
  return scheme == "http" || scheme == "https";
}

RunnerSingleBrowserLifeSpan::RunnerSingleBrowserLifeSpan(
    RunnerHostWindowLifecycle *host_lifecycle,
    std::string label,
    BrowserCallback on_primary_created,
    BrowserCallback on_primary_before_close)
    : host_lifecycle_(host_lifecycle),
      label_(std::move(label)),
      on_primary_created_(std::move(on_primary_created)),
      on_primary_before_close_(std::move(on_primary_before_close))
{
}

void RunnerSingleBrowserLifeSpan::OnAfterCreated(CefRefPtr<CefBrowser> browser)
{
  if (host_lifecycle_)
  {
    host_lifecycle_->OnBrowserCreated(browser);
  }

  if (!browser)
  {
    return;
  }

  ++active_browser_count_;
  if (primary_browser_id_ < 0)
  {
    primary_browser_id_ = browser->GetIdentifier();
    if (on_primary_created_)
    {
      on_primary_created_(browser);
    }
    return;
  }

  ForceCloseUnexpectedBrowser(browser);
}

void RunnerSingleBrowserLifeSpan::OnBeforeClose(CefRefPtr<CefBrowser> browser)
{
  const int browser_id = browser ? browser->GetIdentifier() : -1;
  const bool primary_browser_closing =
      browser_id > 0 && browser_id == primary_browser_id_;

  if (active_browser_count_ > 0)
  {
    --active_browser_count_;
  }
  if (host_lifecycle_)
  {
    host_lifecycle_->OnBrowserBeforeClose(browser);
  }
  if (!primary_browser_closing)
  {
    return;
  }

  primary_browser_id_ = -1;
  if (on_primary_before_close_)
  {
    on_primary_before_close_(browser);
  }
}

void RunnerSingleBrowserLifeSpan::ForceCloseUnexpectedBrowser(CefRefPtr<CefBrowser> browser)
{
  if (!browser)
  {
    return;
  }
  spdlog::warn("{} forcing close for unexpected runner browser id={}",
               label_, browser->GetIdentifier());
  auto host = browser->GetHost();
  if (host)
  {
    host->CloseBrowser(/*force_close=*/true);
  }
}

RunnerTrackedBrowserClient::RunnerTrackedBrowserClient(BrowserTracker *tracker,
                                                       std::string label,
                                                       RunnerHostWindowLifecycle *lifecycle)
    : tracker_(tracker),
      browser_lifetime_(
          lifecycle,
          std::move(label),
          [this](CefRefPtr<CefBrowser> browser)
          {
            if (tracker_)
            {
              tracker_->OnCreated(browser);
            }
          },
          [this](CefRefPtr<CefBrowser> browser)
          {
            static_cast<void>(browser);
            if (tracker_)
            {
              tracker_->OnClosed();
            }
          })
{
}

CefRefPtr<CefLifeSpanHandler> RunnerTrackedBrowserClient::GetLifeSpanHandler()
{
  return this;
}

CefRefPtr<CefDisplayHandler> RunnerTrackedBrowserClient::GetDisplayHandler()
{
  return this;
}

CefRefPtr<CefLoadHandler> RunnerTrackedBrowserClient::GetLoadHandler()
{
  return this;
}

void RunnerTrackedBrowserClient::OnAfterCreated(CefRefPtr<CefBrowser> browser)
{
  browser_lifetime_.OnAfterCreated(browser);
}

void RunnerTrackedBrowserClient::OnBeforeClose(CefRefPtr<CefBrowser> browser)
{
  browser_lifetime_.OnBeforeClose(browser);
}

void RunnerTrackedBrowserClient::OnTitleChange(CefRefPtr<CefBrowser> /*browser*/,
                                               const CefString &title)
{
  if (tracker_)
  {
    tracker_->OnTitle(title.ToString());
  }
}

void RunnerTrackedBrowserClient::OnLoadingStateChange(CefRefPtr<CefBrowser> /*browser*/,
                                                      bool isLoading,
                                                      bool /*canGoBack*/,
                                                      bool /*canGoForward*/)
{
  if (tracker_)
  {
    tracker_->OnLoad(isLoading);
  }
}

BasicLoadClient::BasicLoadClient(BrowserTracker *tracker,
                                 RunnerHostWindowLifecycle *lifecycle)
    : RunnerTrackedBrowserClient(tracker, "runner.basic_load", lifecycle)
{
}

OfflinePreviewClient::OfflinePreviewClient(BrowserTracker *tracker,
                                           RunnerHostWindowLifecycle *lifecycle)
    : RunnerTrackedBrowserClient(tracker, "runner.offline_preview", lifecycle)
{
}

CefRefPtr<CefRequestHandler> OfflinePreviewClient::GetRequestHandler()
{
  return this;
}

CefRefPtr<CefResourceRequestHandler> OfflinePreviewClient::GetResourceRequestHandler(
    CefRefPtr<CefBrowser> /*browser*/,
    CefRefPtr<CefFrame> /*frame*/,
    CefRefPtr<CefRequest> /*request*/,
    bool /*is_navigation*/,
    bool /*is_download*/,
    const CefString & /*request_initiator*/,
    bool & /*disable_default_handling*/)
{
  return this;
}

bool OfflinePreviewClient::OnBeforeBrowse(CefRefPtr<CefBrowser> /*browser*/,
                                          CefRefPtr<CefFrame> /*frame*/,
                                          CefRefPtr<CefRequest> request,
                                          bool /*user_gesture*/,
                                          bool /*is_redirect*/)
{
  if (request)
  {
    const auto url = request->GetURL().ToString();
    if (IsHttpUrl(url))
    {
      blocked_http_.store(true);
      return true;
    }
  }
  return false;
}

cef_return_value_t OfflinePreviewClient::OnBeforeResourceLoad(CefRefPtr<CefBrowser> /*browser*/,
                                                              CefRefPtr<CefFrame> /*frame*/,
                                                              CefRefPtr<CefRequest> request,
                                                              CefRefPtr<CefCallback> /*callback*/)
{
  if (request)
  {
    const auto url = request->GetURL().ToString();
    if (IsHttpUrl(url))
    {
      blocked_http_.store(true);
      return RV_CANCEL;
    }
  }
  return RV_CONTINUE;
}

bool OfflinePreviewClient::blocked_http() const
{
  return blocked_http_.load();
}

void OfflinePreviewClient::ResetBlocked()
{
  blocked_http_.store(false);
}

DevToolsResponse RunDevTools(CefRefPtr<aw::bridge::DevToolsClient> devtools,
                             const std::string &method,
                             const nlohmann::json &params,
                             int timeout_ms)
{
  DevToolsResponse out;
  if (!devtools)
  {
    out.error = "devtools unavailable";
    return out;
  }

  struct WaitState
  {
    std::mutex mu;
    std::condition_variable cv;
    bool done = false;
    DevToolsResponse result;
  };

  auto state = std::make_shared<WaitState>();
  CefPostTask(TID_UI, new LambdaTask([devtools, method, params, state]()
                                     {
                                       devtools->Execute(method, params,
                                                         [state](bool ok, const nlohmann::json &payload,
                                                                 const std::string &error)
                                                         {
                                                           std::lock_guard<std::mutex> lock(state->mu);
                                                           if (state->done)
                                                           {
                                                             return;
                                                           }
                                                           state->result.ok = ok;
                                                           state->result.payload = payload;
                                                           state->result.error = error;
                                                           state->done = true;
                                                           state->cv.notify_all();
                                                         });
                                     }));

  std::unique_lock<std::mutex> lock(state->mu);
  if (!state->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                          [&]()
                          { return state->done; }))
  {
    state->done = true;
    out.error = "devtools timeout";
    return out;
  }
  return state->result;
}

bool WriteBytesAtomic(const std::filesystem::path &path,
                      const std::vector<uint8_t> &data,
                      std::string *error)
{
  auto tmp = path;
  tmp += ".tmp";
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  if (!out.is_open())
  {
    if (error)
    {
      *error = "failed to open temp file";
    }
    return false;
  }
  out.write(reinterpret_cast<const char *>(data.data()),
            static_cast<std::streamsize>(data.size()));
  out.flush();
  if (!out.good())
  {
    if (error)
    {
      *error = "failed to write temp file";
    }
    return false;
  }
  out.close();
  if (out.fail())
  {
    if (error)
    {
      *error = "failed to close temp file";
    }
    return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  if (ec)
  {
    if (error)
    {
      *error = "failed to rename temp file: " + ec.message();
    }
    return false;
  }
  return true;
}

bool WriteTextAtomic(const std::filesystem::path &path,
                     const std::string &data,
                     std::string *error)
{
  auto tmp = path;
  tmp += ".tmp";
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  if (!out.is_open())
  {
    if (error)
    {
      *error = "failed to open temp file";
    }
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  out.flush();
  if (!out.good())
  {
    if (error)
    {
      *error = "failed to write temp file";
    }
    return false;
  }
  out.close();
  if (out.fail())
  {
    if (error)
    {
      *error = "failed to close temp file";
    }
    return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  if (ec)
  {
    if (error)
    {
      *error = "failed to rename temp file: " + ec.message();
    }
    return false;
  }
  return true;
}

} // namespace aw::runner
