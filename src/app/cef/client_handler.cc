#include "app/cef/client_handler.h"

#include <string>

#include "app/cef/ipc_router.h"
#include "app/win/main_window.h"
#include "include/cef_frame.h"
#include "spdlog/spdlog.h"

namespace aw
{

  ClientHandler::ClientHandler(BrowserRole role,
                               MainWindow *main_window,
                               CefRefPtr<IpcRouter> ipc_router)
      : role_(role), main_window_(main_window), ipc_router_(std::move(ipc_router)) {}

  bool ClientHandler::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
                                               CefRefPtr<CefFrame> frame,
                                               CefProcessId source_process,
                                               CefRefPtr<CefProcessMessage> message)
  {
    if (ipc_router_)
    {
      return ipc_router_->router()->OnProcessMessageReceived(browser, frame, source_process,
                                                             message);
    }
    return false;
  }

  void ClientHandler::OnAfterCreated(CefRefPtr<CefBrowser> browser)
  {
    if (main_window_)
    {
      main_window_->OnBrowserCreated(role_, browser);
    }
  }

  void ClientHandler::OnBeforeClose(CefRefPtr<CefBrowser> browser)
  {
    if (main_window_)
    {
      main_window_->OnBrowserBeforeClose(role_, browser);
    }
    if (ipc_router_)
    {
      ipc_router_->router()->OnBeforeClose(browser);
    }
  }

  void ClientHandler::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser,
                                                TerminationStatus status,
                                                int /*error_code*/,
                                                const CefString & /*error_string*/)
  {
    if (ipc_router_)
    {
      ipc_router_->router()->OnRenderProcessTerminated(browser);
    }
  }

  void ClientHandler::OnTitleChange(CefRefPtr<CefBrowser> /*browser*/, const CefString &title)
  {
    if (main_window_)
    {
      main_window_->OnBrowserTitleChange(role_, title.ToString());
    }
  }

  bool ClientHandler::OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
                                     CefRefPtr<CefFrame> frame,
                                     CefRefPtr<CefRequest> /*request*/,
                                     bool /*user_gesture*/,
                                     bool /*is_redirect*/)
  {
    if (ipc_router_)
    {
      ipc_router_->router()->OnBeforeBrowse(browser, frame);
    }
    return false;
  }

  void ClientHandler::OnLoadError(CefRefPtr<CefBrowser> browser,
                                  CefRefPtr<CefFrame> frame,
                                  ErrorCode errorCode,
                                  const CefString &errorText,
                                  const CefString &failedUrl)
  {
    // Ignore errors for sub-frames.
    if (!frame->IsMain())
    {
      return;
    }
    if (errorCode == ERR_ABORTED)
    {
      return;
    }
    spdlog::warn("Load error (role={}): {} url={}",
                 role_ == BrowserRole::kUi ? "ui" : "web", errorText.ToString(),
                 failedUrl.ToString());
  }

} // namespace aw
