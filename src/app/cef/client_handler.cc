#include "app/cef/client_handler.h"

#include <string>

#include "app/cef/ipc_router.h"
#include "app/win/main_window.h"
#include "include/cef_frame.h"
#include "include/cef_parser.h"
#include "include/cef_request.h"
#include "spdlog/spdlog.h"

namespace aw
{
  namespace
  {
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

    bool IsOfflineUrl(const std::string &url)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        return false;
      }
      if (CefString(&parts.scheme) != "app")
      {
        return false;
      }
      if (CefString(&parts.host) != "offline")
      {
        return false;
      }
      return true;
    }
  } // namespace

  ClientHandler::ClientHandler(BrowserRole role,
                               MainWindow *main_window,
                               CefRefPtr<IpcRouter> ipc_router,
                               std::string pane_id)
      : role_(role),
        main_window_(main_window),
        ipc_router_(std::move(ipc_router)),
        pane_id_(std::move(pane_id)) {}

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
      main_window_->OnBrowserCreated(role_, browser, pane_id_);
    }
  }

  void ClientHandler::OnBeforeClose(CefRefPtr<CefBrowser> browser)
  {
    if (main_window_)
    {
      main_window_->OnBrowserBeforeClose(role_, browser, pane_id_);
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
      main_window_->OnBrowserTitleChange(role_, title.ToString(), pane_id_);
    }
  }

  void ClientHandler::OnAddressChange(CefRefPtr<CefBrowser> /*browser*/,
                                      CefRefPtr<CefFrame> frame,
                                      const CefString &url)
  {
    if (!frame || !frame->IsMain())
    {
      return;
    }
    if (main_window_)
    {
      main_window_->OnBrowserAddressChange(role_, url.ToString(), pane_id_);
    }
  }

  bool ClientHandler::OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
                                     CefRefPtr<CefFrame> frame,
                                     CefRefPtr<CefRequest> request,
                                     bool /*user_gesture*/,
                                     bool /*is_redirect*/)
  {
    if (role_ == BrowserRole::kUi && frame && request)
    {
      const auto current = frame->GetURL().ToString();
      if (IsOfflineUrl(current))
      {
        const auto next_url = request->GetURL().ToString();
        if (IsHttpUrl(next_url))
        {
          spdlog::warn("OfflinePreview navigation blocked url={}", next_url);
          return true;
        }
      }
    }
    if (ipc_router_)
    {
      ipc_router_->router()->OnBeforeBrowse(browser, frame);
    }
    return false;
  }

  CefRefPtr<CefResourceRequestHandler> ClientHandler::GetResourceRequestHandler(
      CefRefPtr<CefBrowser> /*browser*/,
      CefRefPtr<CefFrame> /*frame*/,
      CefRefPtr<CefRequest> /*request*/,
      bool /*is_navigation*/,
      bool /*is_download*/,
      const CefString& /*request_initiator*/,
      bool& /*disable_default_handling*/)
  {
    return this;
  }

  cef_return_value_t ClientHandler::OnBeforeResourceLoad(CefRefPtr<CefBrowser> /*browser*/,
                                                         CefRefPtr<CefFrame> frame,
                                                         CefRefPtr<CefRequest> request,
                                                         CefRefPtr<CefCallback> /*callback*/)
  {
    if (role_ == BrowserRole::kUi && frame && request)
    {
      const auto current = frame->GetURL().ToString();
      if (IsOfflineUrl(current))
      {
        const auto url = request->GetURL().ToString();
        if (IsHttpUrl(url))
        {
          spdlog::warn("OfflinePreview resource blocked url={}", url);
          return RV_CANCEL;
        }
      }
    }
    return RV_CONTINUE;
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

  void ClientHandler::OnLoadingStateChange(CefRefPtr<CefBrowser> /*browser*/,
                                           bool isLoading,
                                           bool canGoBack,
                                           bool canGoForward)
  {
    if (main_window_)
    {
      main_window_->OnBrowserLoadStateChange(role_, isLoading, canGoBack, canGoForward, pane_id_);
    }
  }

} // namespace aw
