#include "app/cef/client_app.h"

#include <string>

#include "include/cef_parser.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{
  namespace
  {

    bool IsUiAppUrl(const CefString &url)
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
      if (CefString(&parts.host) != "ui")
      {
        return false;
      }
      return true;
    }

    void InjectNativeBridge(CefRefPtr<CefV8Context> context)
    {
      static const char kBridgeJs[] = R"JS(
(() => {
  if (globalThis.nativeBridge) return;
  function call(method, params) {
    return new Promise((resolve, reject) => {
      const q = globalThis.cefQuery || globalThis.window?.cefQuery;
      if (!q) {
        reject(new Error("cefQuery unavailable (MessageRouter not injected)"));
        return;
      }
      q({
        request: JSON.stringify({ method, params: params ?? {} }),
        onSuccess: (response) => {
          try { resolve(JSON.parse(response)); }
          catch { resolve(response); }
        },
        onFailure: (code, msg) => reject(new Error(msg || String(code)))
      });
    });
  }
  globalThis.nativeBridge = { call };
})();
)JS";

      CefRefPtr<CefV8Value> retval;
      CefRefPtr<CefV8Exception> exception;
      context->Eval(kBridgeJs, "app://ui/native_bridge.js", 1, retval, exception);
    }

  } // namespace

  ClientApp::ClientApp()
  {
    CefMessageRouterConfig config;
    router_ = CefMessageRouterRendererSide::Create(config);
  }

  void ClientApp::OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar)
  {
    // Register app:// as a standard scheme. Standard schemes have URL handling
    // similar to http/https with proper host and path parsing.
    // Flags: STANDARD for http-like behavior, SECURE for HTTPS-like security model,
    // CORS_ENABLED for cross-origin requests, FETCH_ENABLED for fetch API support.
    const int flags = CEF_SCHEME_OPTION_STANDARD |
                      CEF_SCHEME_OPTION_SECURE |
                      CEF_SCHEME_OPTION_CORS_ENABLED |
                      CEF_SCHEME_OPTION_FETCH_ENABLED;
    registrar->AddCustomScheme("app", flags);
  }

  CefRefPtr<CefBrowserProcessHandler> ClientApp::GetBrowserProcessHandler()
  {
    return this;
  }

  CefRefPtr<CefRenderProcessHandler> ClientApp::GetRenderProcessHandler()
  {
    return this;
  }

  void ClientApp::OnContextCreated(CefRefPtr<CefBrowser> browser,
                                   CefRefPtr<CefFrame> frame,
                                   CefRefPtr<CefV8Context> context)
  {
    const auto url = frame->GetURL();
    if (!IsUiAppUrl(url))
    {
      return;
    }

    router_->OnContextCreated(browser, frame, context);
    InjectNativeBridge(context);
  }

  void ClientApp::OnContextReleased(CefRefPtr<CefBrowser> browser,
                                    CefRefPtr<CefFrame> frame,
                                    CefRefPtr<CefV8Context> context)
  {
    if (!IsUiAppUrl(frame->GetURL()))
    {
      return;
    }
    router_->OnContextReleased(browser, frame, context);
  }

  bool ClientApp::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
                                           CefRefPtr<CefFrame> frame,
                                           CefProcessId source_process,
                                           CefRefPtr<CefProcessMessage> message)
  {
    return router_->OnProcessMessageReceived(browser, frame, source_process, message);
  }

} // namespace aw
