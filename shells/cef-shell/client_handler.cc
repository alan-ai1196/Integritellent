#include "cef-shell/client_handler.h"

#include <string>

#include "cef-shell/ipc_router.h"
#include "cef-shell/message_names.h"
#include "cef-shell/win/main_window.h"
#include "include/cef_frame.h"
#include "include/cef_parser.h"
#include "include/cef_process_message.h"
#include "include/cef_request.h"
#include "spdlog/spdlog.h"
#include "util/json.h"

namespace aw
{
  namespace
  {
    bool IsHttpUrl(const std::string &url)
    {
      if (url.empty())
      {
        return false;
      }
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
      if (url.empty())
      {
        return false;
      }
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

    const char *TerminationStatusName(ClientHandler::TerminationStatus status)
    {
      switch (status)
      {
      case TS_ABNORMAL_TERMINATION:
        return "abnormal_termination";
      case TS_PROCESS_WAS_KILLED:
        return "process_was_killed";
      case TS_PROCESS_CRASHED:
        return "process_crashed";
      case TS_PROCESS_OOM:
        return "process_oom";
      default:
        return "unknown";
      }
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
    if (role_ == BrowserRole::kWeb && message && message->GetName() == cefipc::kLinkClickMessageName)
    {
      const auto args = message->GetArgumentList();
      const auto payload_text = args ? args->GetString(0).ToString() : std::string();
      try
      {
        const auto payload = util::ParseJsonOrThrow(payload_text, util::kMaxUntrustedJsonBytes);
        const auto href = payload.value("href", std::string());
        const auto anchor_text = payload.value("text", std::string());
        if (main_window_ && !href.empty())
        {
          main_window_->OnLinkClickRequested(pane_id_, href, anchor_text, "js_injected");
        }
      }
      catch (const std::exception &e)
      {
        spdlog::warn("Link click payload parse failed pane_id={} err={}", pane_id_, e.what());
      }
      return true;
    }
    if (ipc_router_)
    {
      return ipc_router_->router()->OnProcessMessageReceived(browser, frame, source_process,
                                                             message);
    }
    return false;
  }

  bool ClientHandler::OnBeforePopup(CefRefPtr<CefBrowser> /*browser*/,
                                    CefRefPtr<CefFrame> /*frame*/,
                                    int /*popup_id*/,
                                    const CefString &target_url,
                                    const CefString & /*target_frame_name*/,
                                    CefLifeSpanHandler::WindowOpenDisposition target_disposition,
                                    bool user_gesture,
                                    const CefPopupFeatures & /*popupFeatures*/,
                                    CefWindowInfo & /*windowInfo*/,
                                    CefRefPtr<CefClient> & /*client*/,
                                    CefBrowserSettings & /*settings*/,
                                    CefRefPtr<CefDictionaryValue> & /*extra_info*/,
                                    bool * /*no_javascript_access*/)
  {
    // Intercept all popups/new windows from live panes to keep them inside Integritellent.
    // Forward the URL to UI via a custom event so it can create a new tab.
    const auto url = target_url.ToString();
    const char *disposition_name = "unknown";
    switch (target_disposition)
    {
    case CEF_WOD_NEW_FOREGROUND_TAB:
      disposition_name = "new_foreground_tab";
      break;
    case CEF_WOD_NEW_BACKGROUND_TAB:
      disposition_name = "new_background_tab";
      break;
    case CEF_WOD_NEW_POPUP:
      disposition_name = "new_popup";
      break;
    case CEF_WOD_NEW_WINDOW:
      disposition_name = "new_window";
      break;
    default:
      break;
    }
    spdlog::info("OnBeforePopup intercepted url={} disposition={} pane_id={} user_gesture={}",
                 url, disposition_name, pane_id_, user_gesture);

    // Forward to main_window to dispatch to UI for tab creation
    if (main_window_ && !url.empty())
    {
      main_window_->OnPopupRequested(pane_id_, url, disposition_name, user_gesture);
    }

    // Return true to cancel the popup (we handle it internally)
    return true;
  }

  void ClientHandler::OnAfterCreated(CefRefPtr<CefBrowser> browser)
  {
    if (main_window_)
    {
      main_window_->OnBrowserCreated(role_, browser, pane_id_);
    }
  }

  bool ClientHandler::DoClose(CefRefPtr<CefBrowser> browser)
  {
    const auto browser_id = browser ? browser->GetIdentifier() : -1;
    spdlog::info("DoClose role={} browser_id={} pane_id={}",
                 role_ == BrowserRole::kUi ? "ui" : "web",
                 browser_id,
                 pane_id_);
    return false;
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
    spdlog::warn("Render process terminated role={} browser_id={} pane_id={} status={}",
                 role_ == BrowserRole::kUi ? "ui" : "web",
                 browser ? browser->GetIdentifier() : -1,
                 pane_id_,
                 TerminationStatusName(status));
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
                                     bool user_gesture,
                                     bool /*is_redirect*/)
  {
    if (role_ == BrowserRole::kWeb && frame && frame->IsMain() && request)
    {
      const auto next_url = request->GetURL().ToString();
      const auto transition = static_cast<cef_transition_type_t>(
          request->GetTransitionType() & TT_SOURCE_MASK);
      if (user_gesture && transition == TT_LINK && IsHttpUrl(next_url))
      {
        if (main_window_)
        {
          main_window_->OnLinkClickRequested(
              pane_id_, next_url, "", "navtype_linkclicked");
        }
        return true;
      }
    }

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
      const CefString & /*request_initiator*/,
      bool & /*disable_default_handling*/)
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
    spdlog::warn("Load error role={} browser_id={} pane_id={} error={} url={}",
                 role_ == BrowserRole::kUi ? "ui" : "web",
                 browser ? browser->GetIdentifier() : -1,
                 pane_id_,
                 errorText.ToString(),
                 failedUrl.ToString());
  }

  void ClientHandler::OnLoadEnd(CefRefPtr<CefBrowser> browser,
                                CefRefPtr<CefFrame> frame,
                                int /*httpStatusCode*/)
  {
    if (role_ == BrowserRole::kWeb && main_window_ && frame && frame->IsMain())
    {
      main_window_->InjectLinkCaptureScript(browser, pane_id_);
    }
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
