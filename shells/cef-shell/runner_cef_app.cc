#include "cef-shell/runner_cef_app.h"

#include <string>

#include "cef-shell/native_bridge_injection.h"
#include "cef-shell/message_names.h"
#include "include/cef_browser.h"
#include "include/cef_command_line.h"
#include "include/cef_frame.h"
#include "include/cef_parser.h"
#include "include/cef_process_message.h"
#include "include/cef_v8.h"
#include "util/fs.h"

namespace aw::runner
{

void RunnerCefApp::OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar)
{
  const int flags = CEF_SCHEME_OPTION_STANDARD |
                    CEF_SCHEME_OPTION_SECURE |
                    CEF_SCHEME_OPTION_CORS_ENABLED |
                    CEF_SCHEME_OPTION_FETCH_ENABLED;
  registrar->AddCustomScheme("app", flags);
}

void RunnerCefApp::OnBeforeCommandLineProcessing(const CefString &process_type,
                                                 CefRefPtr<CefCommandLine> command_line)
{
  if (process_type.empty())
  {
    command_line->AppendSwitch("disable-gpu");
    command_line->AppendSwitch("disable-gpu-compositing");
  }
}

CefRefPtr<CefRenderProcessHandler> RunnerCefApp::GetRenderProcessHandler()
{
  return this;
}

void RunnerCefApp::OnContextCreated(CefRefPtr<CefBrowser> /*browser*/,
                                    CefRefPtr<CefFrame> frame,
                                    CefRefPtr<CefV8Context> context)
{
  if (!frame || !frame->IsMain() || !ShouldInjectNativeBridge(frame->GetURL()))
  {
    return;
  }
  InjectRunnerNativeBridge(context);
}

bool RunnerCefApp::OnProcessMessageReceived(CefRefPtr<CefBrowser> /*browser*/,
                                            CefRefPtr<CefFrame> frame,
                                            CefProcessId /*source_process*/,
                                            CefRefPtr<CefProcessMessage> message)
{
  if (!message || message->GetName() != aw::cefipc::kUiEventMessageName ||
      !frame || !ShouldInjectNativeBridge(frame->GetURL()))
  {
    return false;
  }
  return cefipc::DispatchProcessMessageToNativeBridge(frame, message);
}

bool RunnerCefApp::ShouldInjectNativeBridge(const CefString &url)
{
  CefURLParts parts;
  if (!CefParseURL(url, parts))
  {
    return false;
  }
  if (CefString(&parts.scheme) == "app" && CefString(&parts.host) == "ui")
  {
    return true;
  }
  if (CefString(&parts.scheme) != "file")
  {
    return false;
  }
  const auto lower = aw::util::ToLowerAscii(url.ToString());
  return lower.find("native_bridge_dispatch_selfcheck.html") != std::string::npos;
}

void RunnerCefApp::InjectRunnerNativeBridge(CefRefPtr<CefV8Context> context)
{
  static const std::string kBridgeJs =
      cefipc::BuildNativeBridgeScript(cefipc::kRunnerNativeBridgeCallBody);

  CefRefPtr<CefV8Value> retval;
  CefRefPtr<CefV8Exception> exception;
  context->Eval(kBridgeJs, cefipc::kRunnerNativeBridgeSourceUrl, 1, retval, exception);
}

} // namespace aw::runner
