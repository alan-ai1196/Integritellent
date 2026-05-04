#pragma once

#include "include/cef_app.h"

namespace aw::runner
{

class RunnerCefApp final : public CefApp,
                           public CefRenderProcessHandler
{
public:
  void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override;
  void OnBeforeCommandLineProcessing(const CefString &process_type,
                                     CefRefPtr<CefCommandLine> command_line) override;
  CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override;
  void OnContextCreated(CefRefPtr<CefBrowser> browser,
                        CefRefPtr<CefFrame> frame,
                        CefRefPtr<CefV8Context> context) override;
  bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
                                CefRefPtr<CefFrame> frame,
                                CefProcessId source_process,
                                CefRefPtr<CefProcessMessage> message) override;

private:
  static bool ShouldInjectNativeBridge(const CefString &url);
  static void InjectRunnerNativeBridge(CefRefPtr<CefV8Context> context);

  IMPLEMENT_REFCOUNTING(RunnerCefApp);
};

} // namespace aw::runner
