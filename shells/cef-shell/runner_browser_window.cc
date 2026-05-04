#include "cef-shell/runner_browser_window.h"

#include "include/cef_app.h"
#include "include/cef_task.h"

namespace aw::runner
{
  LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                          LPARAM lparam);

  namespace
  {
    constexpr UINT kRunnerFinalizeCloseMessage = WM_APP + 0x241;

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

    HWND CreateHiddenWindow(int width, int height,
                            RunnerHostWindowLifecycle *lifecycle = nullptr)
    {
      static const wchar_t kClassName[] = L"IntegritellentRunnerWindow";

      WNDCLASSEXW wc = {};
      wc.cbSize = sizeof(WNDCLASSEXW);
      wc.lpfnWndProc = RunnerHiddenWindowProc;
      wc.hInstance = GetModuleHandleW(nullptr);
      wc.lpszClassName = kClassName;
      RegisterClassExW(&wc);

      HWND hwnd = CreateWindowExW(0, kClassName, L"Integritellent Runner",
                                  WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                  width, height, nullptr, nullptr, wc.hInstance,
                                  lifecycle);
      return hwnd;
    }
  } // namespace

  void PostDelayed(int delay_ms, std::function<void()> fn)
  {
    CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
  }

  HWND RunnerHostWindowLifecycle::Create(int width, int height)
  {
    hwnd_ = CreateHiddenWindow(width, height, this);
    return hwnd_;
  }

  HWND RunnerHostWindowLifecycle::hwnd() const
  {
    return hwnd_;
  }

  void RunnerHostWindowLifecycle::OnBrowserCreated(CefRefPtr<CefBrowser> browser)
  {
    if (!browser)
    {
      return;
    }

    browser_ids_.insert(browser->GetIdentifier());
    if (!primary_browser_ || browser_ids_.size() == 1)
    {
      primary_browser_ = browser;
    }
    if (close_state_ != CloseState::kMessageLoopQuit)
    {
      close_state_ = CloseState::kRunning;
    }
  }

  void RunnerHostWindowLifecycle::OnBrowserBeforeClose(CefRefPtr<CefBrowser> browser)
  {
    const int browser_id = browser ? browser->GetIdentifier() : -1;
    if (browser_id > 0)
    {
      browser_ids_.erase(browser_id);
      if (primary_browser_ && primary_browser_->GetIdentifier() == browser_id)
      {
        primary_browser_ = nullptr;
      }
    }

    if (browser_ids_.empty())
    {
      if (shutdown_requested_)
      {
        QueueFinalizeHostWindowClose();
      }
      else if (close_state_ != CloseState::kMessageLoopQuit)
      {
        close_state_ = CloseState::kRunning;
      }
    }
  }

  void RunnerHostWindowLifecycle::RequestBrowserClose(CefRefPtr<CefBrowser> browser)
  {
    if (close_state_ == CloseState::kHostWindowClosing ||
        close_state_ == CloseState::kHostWindowDestroyed ||
        close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    if (!browser)
    {
      browser = primary_browser_;
    }

    if (browser && browser->GetHost())
    {
      close_state_ = CloseState::kBrowserClosing;
      browser->GetHost()->TryCloseBrowser();
      return;
    }

    if (shutdown_requested_)
    {
      FinalizeHostWindowClose();
    }
  }

  void RunnerHostWindowLifecycle::RequestShutdown(CefRefPtr<CefBrowser> browser)
  {
    shutdown_requested_ = true;
    RequestBrowserClose(browser);
  }

  void RunnerHostWindowLifecycle::DestroyHostWindowIfNeeded()
  {
    auto hwnd = hwnd_;
    if (hwnd && IsWindow(hwnd))
    {
      DestroyWindow(hwnd);
    }
    hwnd_ = nullptr;
  }

  LRESULT RunnerHostWindowLifecycle::HandleWindowMessage(HWND hwnd,
                                                         UINT message,
                                                         WPARAM wparam,
                                                         LPARAM lparam)
  {
    switch (message)
    {
    case kRunnerFinalizeCloseMessage:
      FinalizeHostWindowClose();
      return 0;
    case WM_CLOSE:
      if (shutdown_requested_)
      {
        FinalizeHostWindowClose();
      }
      return 0;
    case WM_DESTROY:
      if (close_state_ != CloseState::kMessageLoopQuit)
      {
        close_state_ = CloseState::kHostWindowDestroyed;
      }
      MaybeQuitMessageLoop();
      return 0;
    case WM_NCDESTROY:
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
      hwnd_ = nullptr;
      if (close_state_ != CloseState::kMessageLoopQuit)
      {
        close_state_ = CloseState::kHostWindowDestroyed;
      }
      MaybeQuitMessageLoop();
      break;
    default:
      break;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  void RunnerHostWindowLifecycle::FinalizeHostWindowClose()
  {
    if (close_state_ == CloseState::kHostWindowDestroyed ||
        close_state_ == CloseState::kMessageLoopQuit)
    {
      MaybeQuitMessageLoop();
      return;
    }

    close_state_ = CloseState::kHostWindowClosing;
    auto hwnd = hwnd_;
    if (!hwnd || !IsWindow(hwnd))
    {
      hwnd_ = nullptr;
      close_state_ = CloseState::kHostWindowDestroyed;
      MaybeQuitMessageLoop();
      return;
    }

    DestroyWindow(hwnd);
  }

  void RunnerHostWindowLifecycle::QueueFinalizeHostWindowClose()
  {
    auto hwnd = hwnd_;
    if (hwnd && IsWindow(hwnd))
    {
      PostMessageW(hwnd, kRunnerFinalizeCloseMessage, 0, 0);
      return;
    }
    FinalizeHostWindowClose();
  }

  void RunnerHostWindowLifecycle::RequestMessageLoopQuit()
  {
    if (close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    close_state_ = CloseState::kMessageLoopQuit;
    CefPostTask(TID_UI, new LambdaTask([]()
                                       { CefQuitMessageLoop(); }));
  }

  void RunnerHostWindowLifecycle::MaybeQuitMessageLoop()
  {
    if (!shutdown_requested_ || close_state_ == CloseState::kMessageLoopQuit)
    {
      return;
    }

    if (!browser_ids_.empty())
    {
      return;
    }

    const bool host_destroyed = close_state_ == CloseState::kHostWindowDestroyed ||
                                !hwnd_ || !IsWindow(hwnd_);
    if (!host_destroyed)
    {
      return;
    }

    RequestMessageLoopQuit();
  }

  LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
  {
    auto *lifecycle = reinterpret_cast<RunnerHostWindowLifecycle *>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
      auto *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
      lifecycle = reinterpret_cast<RunnerHostWindowLifecycle *>(create->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(lifecycle));
      if (lifecycle)
      {
        lifecycle->hwnd_ = hwnd;
      }
    }

    if (lifecycle)
    {
      return lifecycle->HandleWindowMessage(hwnd, message, wparam, lparam);
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  bool RunnerBrowserHarness::CreateHostWindow(int width, int height, std::string *error)
  {
    hwnd_ = lifecycle_.Create(width, height);
    if (hwnd_)
    {
      return true;
    }
    if (error)
    {
      *error = "failed to create hidden window";
    }
    return false;
  }

  HWND RunnerBrowserHarness::hwnd() const
  {
    return hwnd_;
  }

  RunnerHostWindowLifecycle *RunnerBrowserHarness::lifecycle()
  {
    return &lifecycle_;
  }

  void RunnerBrowserHarness::RequestShutdown(CefRefPtr<CefBrowser> browser)
  {
    lifecycle_.RequestShutdown(browser);
  }

  void RunnerBrowserHarness::RequestShutdownAsync(CefRefPtr<CefBrowser> browser)
  {
    CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                       { lifecycle_.RequestShutdown(browser); }));
  }

  void RunnerBrowserHarness::RequestBrowserCloseAsync(CefRefPtr<CefBrowser> browser)
  {
    CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                       { lifecycle_.RequestBrowserClose(browser); }));
  }

  bool RunnerBrowserHarness::CreateBrowserAsync(const CefRect &bounds,
                                                CefRefPtr<CefClient> client,
                                                const std::string &url)
  {
    if (!hwnd_ || !IsWindow(hwnd_))
    {
      return false;
    }
    CefPostTask(TID_UI, new LambdaTask([hwnd = hwnd_, bounds, client, url]()
                                       {
                                         CefWindowInfo info;
                                         info.SetAsChild(hwnd, bounds);
                                         CefBrowserSettings browser_settings;
                                         CefBrowserHost::CreateBrowser(info, client, url,
                                                                       browser_settings, nullptr, nullptr);
                                       }));
    return true;
  }

  CefRefPtr<CefBrowser> RunnerBrowserHarness::CreateBrowserSync(const CefRect &bounds,
                                                                CefRefPtr<CefClient> client,
                                                                const std::string &url,
                                                                std::string *error)
  {
    if (!hwnd_ || !IsWindow(hwnd_))
    {
      if (error && error->empty())
      {
        *error = "runner browser harness window not ready";
      }
      return nullptr;
    }
    CefWindowInfo info;
    info.SetAsChild(hwnd_, bounds);
    CefBrowserSettings browser_settings;
    auto browser = CefBrowserHost::CreateBrowserSync(
        info, client, url, browser_settings, nullptr, nullptr);
    if (!browser && error && error->empty())
    {
      *error = "failed to create runner browser";
    }
    return browser;
  }

  void RunnerBrowserHarness::DestroyHostWindowIfNeeded()
  {
    lifecycle_.DestroyHostWindowIfNeeded();
    hwnd_ = nullptr;
  }

} // namespace aw::runner
