#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "cef-shell/devtools_client.h"
#include "cef-shell/runner_browser_window.h"
#include "include/cef_browser.h"
#include "include/cef_callback.h"
#include "include/cef_client.h"
#include "include/cef_frame.h"
#include "include/cef_life_span_handler.h"
#include "include/cef_display_handler.h"
#include "include/cef_load_handler.h"
#include "include/cef_request_handler.h"
#include "include/cef_resource_request_handler.h"
#include "include/cef_parser.h"
#include "nlohmann/json.hpp"

namespace aw::runner
{

struct BrowserTracker
{
  std::mutex mu;
  std::condition_variable cv;
  CefRefPtr<CefBrowser> browser;
  CefRefPtr<aw::bridge::DevToolsClient> devtools;
  bool enable_devtools = false;
  bool created = false;
  bool loaded = false;
  bool closed = false;
  std::string title;

  explicit BrowserTracker(bool enable_devtools_client = false);

  void ResetLoad();
  void OnCreated(CefRefPtr<CefBrowser> browser);
  void OnClosed();
  void OnLoad(bool is_loading);
  void OnTitle(const std::string &value);
  bool WaitForCreated(int timeout_ms);
  bool WaitForLoaded(int timeout_ms);
  bool WaitForClosed(int timeout_ms);
  bool WaitForTitle(const std::string &expected, int timeout_ms);
  CefRefPtr<CefBrowser> browser_copy();
  CefRefPtr<aw::bridge::DevToolsClient> devtools_copy();
  void ReleaseRefs();
};

bool IsHttpUrl(const std::string &url);

class RunnerSingleBrowserLifeSpan
{
public:
  using BrowserCallback = std::function<void(CefRefPtr<CefBrowser>)>;

  RunnerSingleBrowserLifeSpan(RunnerHostWindowLifecycle *host_lifecycle,
                              std::string label,
                              BrowserCallback on_primary_created,
                              BrowserCallback on_primary_before_close);

  void OnAfterCreated(CefRefPtr<CefBrowser> browser);
  void OnBeforeClose(CefRefPtr<CefBrowser> browser);

private:
  void ForceCloseUnexpectedBrowser(CefRefPtr<CefBrowser> browser);

  RunnerHostWindowLifecycle *host_lifecycle_ = nullptr;
  std::string label_;
  BrowserCallback on_primary_created_;
  BrowserCallback on_primary_before_close_;
  int primary_browser_id_ = -1;
  int active_browser_count_ = 0;
};

class RunnerTrackedBrowserClient : public CefClient,
                                   public CefLifeSpanHandler,
                                   public CefDisplayHandler,
                                   public CefLoadHandler
{
public:
  RunnerTrackedBrowserClient(BrowserTracker *tracker,
                             std::string label,
                             RunnerHostWindowLifecycle *lifecycle = nullptr);

  CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override;
  CefRefPtr<CefDisplayHandler> GetDisplayHandler() override;
  CefRefPtr<CefLoadHandler> GetLoadHandler() override;

  void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
  void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;
  void OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString &title) override;
  void OnLoadingStateChange(CefRefPtr<CefBrowser> browser,
                            bool isLoading,
                            bool canGoBack,
                            bool canGoForward) override;

private:
  BrowserTracker *tracker_ = nullptr;
  RunnerSingleBrowserLifeSpan browser_lifetime_;

  IMPLEMENT_REFCOUNTING(RunnerTrackedBrowserClient);
};

class BasicLoadClient final : public RunnerTrackedBrowserClient
{
public:
  explicit BasicLoadClient(BrowserTracker *tracker,
                           RunnerHostWindowLifecycle *lifecycle = nullptr);
};

class OfflinePreviewClient final : public RunnerTrackedBrowserClient,
                                   public CefRequestHandler,
                                   public CefResourceRequestHandler
{
public:
  explicit OfflinePreviewClient(BrowserTracker *tracker,
                                RunnerHostWindowLifecycle *lifecycle = nullptr);

  CefRefPtr<CefRequestHandler> GetRequestHandler() override;
  CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
      CefRefPtr<CefBrowser> browser,
      CefRefPtr<CefFrame> frame,
      CefRefPtr<CefRequest> request,
      bool is_navigation,
      bool is_download,
      const CefString &request_initiator,
      bool &disable_default_handling) override;
  bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
                      CefRefPtr<CefFrame> frame,
                      CefRefPtr<CefRequest> request,
                      bool user_gesture,
                      bool is_redirect) override;
  cef_return_value_t OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,
                                          CefRefPtr<CefFrame> frame,
                                          CefRefPtr<CefRequest> request,
                                          CefRefPtr<CefCallback> callback) override;

  bool blocked_http() const;
  void ResetBlocked();

private:
  std::atomic<bool> blocked_http_{false};

  IMPLEMENT_REFCOUNTING(OfflinePreviewClient);
};

struct DevToolsResponse
{
  bool ok = false;
  nlohmann::json payload;
  std::string error;
};

DevToolsResponse RunDevTools(CefRefPtr<aw::bridge::DevToolsClient> devtools,
                             const std::string &method,
                             const nlohmann::json &params,
                             int timeout_ms);

bool WriteBytesAtomic(const std::filesystem::path &path,
                      const std::vector<uint8_t> &data,
                      std::string *error);

bool WriteTextAtomic(const std::filesystem::path &path,
                     const std::string &data,
                     std::string *error);

} // namespace aw::runner
