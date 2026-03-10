#include "app/cef/client_app.h"

#include <string>

#include "include/cef_browser.h"
#include "include/cef_frame.h"
#include "include/cef_parser.h"
#include "include/cef_process_message.h"
#include "include/cef_v8.h"
#include "include/wrapper/cef_message_router.h"
#include <cstdlib>
#include <optional>

#include "app/cef/message_names.h"
#include "include/cef_command_line.h"
#include "util/fs.h"
#include "util/json_canon.h"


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

    bool IsHttpOrHttpsUrl(const CefString &url)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        return false;
      }
      const auto scheme = CefString(&parts.scheme).ToString();
      return scheme == "http" || scheme == "https";
    }

    void InjectNativeBridge(CefRefPtr<CefV8Context> context)
    {
      static const char kBridgeJs[] = R"JS(
(() => {
  if (globalThis.nativeBridge) return;
  const listeners = new Set();
  const queued = [];

  function dispatch(message) {
    if (!message || typeof message.type !== "string" || !message.type) {
      return;
    }
    if (listeners.size === 0) {
      queued.push(message);
      return;
    }
    for (const listener of Array.from(listeners)) {
      try {
        listener(message);
      } catch (error) {
        console.error("nativeBridge listener failed", error);
      }
    }
  }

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

  function subscribe(listener) {
    if (typeof listener !== "function") {
      throw new TypeError("nativeBridge.subscribe requires a function");
    }
    listeners.add(listener);
    if (queued.length > 0) {
      const pending = queued.splice(0, queued.length);
      for (const message of pending) {
        try {
          listener(message);
        } catch (error) {
          console.error("nativeBridge queued listener failed", error);
        }
      }
    }
    return () => {
      listeners.delete(listener);
    };
  }

  function __dispatch(type, payloadJson) {
    let payload = {};
    if (typeof payloadJson === "string" && payloadJson.length > 0) {
      try {
        payload = JSON.parse(payloadJson);
      } catch {
        payload = { raw: payloadJson };
      }
    }
    dispatch({ type, payload });
  }

  globalThis.nativeBridge = { call, subscribe, __dispatch };
})();
)JS";

      CefRefPtr<CefV8Value> retval;
      CefRefPtr<CefV8Exception> exception;
      context->Eval(kBridgeJs, "app://ui/native_bridge.js", 1, retval, exception);
    }

    class LinkCaptureV8Handler final : public CefV8Handler
    {
    public:
      explicit LinkCaptureV8Handler(CefRefPtr<CefFrame> frame) : frame_(std::move(frame)) {}

      bool Execute(const CefString &name,
                   CefRefPtr<CefV8Value> /*object*/,
                   const CefV8ValueList &arguments,
                   CefRefPtr<CefV8Value> &retval,
                   CefString &exception) override
      {
        if (name != "__integritellentReportLinkClick")
        {
          return false;
        }
        if (arguments.empty() || !arguments[0] || !arguments[0]->IsString())
        {
          exception = "expected JSON payload string";
          return true;
        }
        if (!frame_)
        {
          exception = "frame unavailable";
          return true;
        }
        auto message = CefProcessMessage::Create(cefipc::kLinkClickMessageName);
        message->GetArgumentList()->SetString(0, arguments[0]->GetStringValue());
        frame_->SendProcessMessage(PID_BROWSER, message);
        retval = CefV8Value::CreateBool(true);
        return true;
      }

    private:
      CefRefPtr<CefFrame> frame_;

      IMPLEMENT_REFCOUNTING(LinkCaptureV8Handler);
    };

    void InjectLinkCaptureReporter(CefRefPtr<CefFrame> frame, CefRefPtr<CefV8Context> context)
    {
      if (!frame || !context)
      {
        return;
      }
      auto global = context->GetGlobal();
      if (!global)
      {
        return;
      }
      auto handler = new LinkCaptureV8Handler(frame);
      auto fn = CefV8Value::CreateFunction("__integritellentReportLinkClick", handler);
      global->SetValue("__integritellentReportLinkClick", fn, V8_PROPERTY_ATTRIBUTE_NONE);
    }
    std::string GetEnvLower(const char* key)
    {
      const char* v = std::getenv(key);
      if (!v)
      {
        return "";
      }
      return aw::util::ToLowerAscii(std::string(v));
    }

    std::filesystem::path GetUiSettingsPathForStartup()
    {
      return aw::util::GetAppDataDir() / "ui_settings.json";
    }

    nlohmann::json LoadUiSettingsForStartup()
    {
      auto bytes = aw::util::ReadFileBytes(GetUiSettingsPathForStartup());
      if (!bytes)
      {
        return nlohmann::json::object();
      }
      std::string text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
      try
      {
        auto j = aw::util::ParseJsonStrict(text);
        if (j.is_object())
        {
          return j;
        }
      }
      catch (...)
      {
      }
      return nlohmann::json::object();
    }

    std::string NormalizeBackend(std::string v)
    {
      v = aw::util::ToLowerAscii(std::move(v));
      // cheap trim
      while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front())))
        v.erase(v.begin());
      while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back())))
        v.pop_back();
      return v;
    }

    bool IsValidBackend(const std::string& v)
    {
      return v == "auto" || v == "d3d11on12" || v == "gl" || v == "safe";
    }

    bool Dx12RuntimePresentStartup()
    {
#ifdef _WIN32
      HMODULE mod = ::LoadLibraryW(L"d3d12.dll");
      if (!mod)
      {
        return false;
      }
      const auto proc = ::GetProcAddress(mod, "D3D12CreateDevice");
      ::FreeLibrary(mod);
      return proc != nullptr;
#else
      return false;
#endif
    }

    void AppendSwitchOnce(CefRefPtr<CefCommandLine> cmd, const char* name)
    {
      if (cmd && !cmd->HasSwitch(name))
      {
        cmd->AppendSwitch(name);
      }
    }

    void AppendSwitchWithValueOnce(CefRefPtr<CefCommandLine> cmd,
      const char* name,
      const char* value)
    {
      if (cmd && !cmd->HasSwitch(name))
      {
        cmd->AppendSwitchWithValue(name, value);
      }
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

  void ClientApp::OnBeforeCommandLineProcessing(
    const CefString& process_type,
    CefRefPtr<CefCommandLine> command_line)
  {
    // Only set switches for the browser process. Child processes inherit.
    if (!process_type.empty())
    {
      return;
    }

    // 1) Highest priority: env override (for debugging / emergency)
    // Accept either key:
    // - INTEGRITELLENT_RENDER_MODE
    // - INTEGRITELLENT_RENDER_BACKEND
    std::string mode = GetEnvLower("INTEGRITELLENT_RENDER_MODE");
    if (mode.empty())
    {
      mode = GetEnvLower("INTEGRITELLENT_RENDER_BACKEND");
    }
    mode = NormalizeBackend(std::move(mode));

    // 2) Otherwise: load persisted UI settings
    nlohmann::json settings = LoadUiSettingsForStartup();
    std::string pref = NormalizeBackend(
      settings.value("render_backend", std::string("auto")));
    if (!IsValidBackend(pref))
    {
      pref = "auto";
    }
    const bool auto_fallback = settings.value("render_auto_fallback", true);

    std::string desired = !mode.empty() ? mode : pref;
    if (!IsValidBackend(desired))
    {
      desired = "auto";
    }

    const bool dx12_present = Dx12RuntimePresentStartup();

    // 3) Resolve effective backend (auto downgrade)
    std::string effective = desired;

    if (desired == "auto")
    {
      // Your validated best default:
      effective = dx12_present ? "d3d11on12" : "gl";
    }
    else if (desired == "d3d11on12")
    {
      if (auto_fallback && !dx12_present)
      {
        effective = "gl";
      }
    }

    // 4) Apply switches
    if (effective == "safe")
    {
      // Minimal safe mode (you verified A works)
      AppendSwitchOnce(command_line, "disable-gpu-compositing");
      return;
    }

    if (effective == "gl")
    {
      AppendSwitchWithValueOnce(command_line, "use-angle", "gl");
      return;
    }

    if (effective == "d3d11on12")
    {
      AppendSwitchWithValueOnce(command_line, "use-angle", "d3d11on12");
      return;
    }

    // Fallback: do nothing (CEF default).
  }

  void ClientApp::OnContextCreated(CefRefPtr<CefBrowser> browser,
                                   CefRefPtr<CefFrame> frame,
                                   CefRefPtr<CefV8Context> context)
  {
    const auto url = frame->GetURL();
    if (!IsUiAppUrl(url))
    {
      if (frame && frame->IsMain() && IsHttpOrHttpsUrl(url))
      {
        InjectLinkCaptureReporter(frame, context);
      }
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
    if (message && message->GetName() == cefipc::kUiEventMessageName && frame && IsUiAppUrl(frame->GetURL()))
    {
      const auto args = message->GetArgumentList();
      const auto event_name = args ? args->GetString(0) : CefString();
      const auto payload_json = args ? args->GetString(1) : CefString();
      auto context = frame->GetV8Context();
      if (!context || !context->Enter())
      {
        return false;
      }
      bool handled = false;
      do
      {
        auto global = context->GetGlobal();
        if (!global)
        {
          break;
        }
        auto native_bridge = global->GetValue("nativeBridge");
        if (!native_bridge || !native_bridge->IsObject())
        {
          break;
        }
        auto dispatch = native_bridge->GetValue("__dispatch");
        if (!dispatch || !dispatch->IsFunction())
        {
          break;
        }
        CefV8ValueList dispatch_args;
        dispatch_args.push_back(CefV8Value::CreateString(event_name));
        dispatch_args.push_back(CefV8Value::CreateString(payload_json));
        dispatch->ExecuteFunction(native_bridge, dispatch_args);
        handled = true;
      } while (false);
      context->Exit();
      return handled;
    }
    return router_->OnProcessMessageReceived(browser, frame, source_process, message);
  }

} // namespace aw
