#pragma once

#include <functional>
#include <string>
#include <unordered_set>

#include <windows.h>

#include "include/cef_browser.h"
#include "include/cef_client.h"

namespace aw::runner
{

void PostDelayed(int delay_ms, std::function<void()> fn);

class RunnerHostWindowLifecycle
{
public:
  HWND Create(int width, int height);
  HWND hwnd() const;

  void OnBrowserCreated(CefRefPtr<CefBrowser> browser);
  void OnBrowserBeforeClose(CefRefPtr<CefBrowser> browser);
  void RequestBrowserClose(CefRefPtr<CefBrowser> browser = nullptr);
  void RequestShutdown(CefRefPtr<CefBrowser> browser = nullptr);
  void DestroyHostWindowIfNeeded();
  LRESULT HandleWindowMessage(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

private:
  friend LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message,
                                                 WPARAM wparam, LPARAM lparam);

  enum class CloseState
  {
    kRunning,
    kBrowserClosing,
    kHostWindowClosing,
    kHostWindowDestroyed,
    kMessageLoopQuit,
  };

  void FinalizeHostWindowClose();
  void QueueFinalizeHostWindowClose();
  void RequestMessageLoopQuit();
  void MaybeQuitMessageLoop();

  HWND hwnd_ = nullptr;
  CefRefPtr<CefBrowser> primary_browser_;
  std::unordered_set<int> browser_ids_;
  bool shutdown_requested_ = false;
  CloseState close_state_ = CloseState::kRunning;
};

class RunnerBrowserHarness
{
public:
  bool CreateHostWindow(int width, int height, std::string *error);
  HWND hwnd() const;
  RunnerHostWindowLifecycle *lifecycle();
  void RequestShutdown(CefRefPtr<CefBrowser> browser = nullptr);
  void RequestShutdownAsync(CefRefPtr<CefBrowser> browser = nullptr);
  void RequestBrowserCloseAsync(CefRefPtr<CefBrowser> browser);
  bool CreateBrowserAsync(const CefRect &bounds,
                          CefRefPtr<CefClient> client,
                          const std::string &url);
  CefRefPtr<CefBrowser> CreateBrowserSync(const CefRect &bounds,
                                          CefRefPtr<CefClient> client,
                                          const std::string &url,
                                          std::string *error);
  void DestroyHostWindowIfNeeded();

private:
  RunnerHostWindowLifecycle lifecycle_;
  HWND hwnd_ = nullptr;
};

} // namespace aw::runner
