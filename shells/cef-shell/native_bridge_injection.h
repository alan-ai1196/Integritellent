#pragma once

#include "include/cef_process_message.h"
#include "include/cef_v8.h"

#include <string>
#include <string_view>

namespace aw::cefipc
{
  inline constexpr std::string_view kNativeBridgeCallBodyToken = "/*__NATIVE_BRIDGE_CALL_BODY__*/";

  inline constexpr char kNativeBridgeScriptTemplate[] = R"JS(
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
    /*__NATIVE_BRIDGE_CALL_BODY__*/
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

  inline constexpr char kAppNativeBridgeCallBody[] = R"JS(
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
)JS";

  inline constexpr char kRunnerNativeBridgeCallBody[] = R"JS(
return Promise.reject(new Error("runner native bridge does not support call()"));
)JS";

  inline constexpr char kAppNativeBridgeSourceUrl[] = "app://ui/native_bridge.js";
  inline constexpr char kRunnerNativeBridgeSourceUrl[] = "app://ui/runner_native_bridge.js";

  inline std::string BuildNativeBridgeScript(std::string_view call_body)
  {
    std::string script(kNativeBridgeScriptTemplate);
    const auto pos = script.find(kNativeBridgeCallBodyToken);
    if (pos != std::string::npos)
    {
      script.replace(pos, kNativeBridgeCallBodyToken.size(), call_body);
    }
    return script;
  }

  inline bool DispatchProcessMessageToNativeBridge(CefRefPtr<CefFrame> frame,
                                                   CefRefPtr<CefProcessMessage> message)
  {
    if (!frame || !message)
    {
      return false;
    }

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

      auto args = message->GetArgumentList();
      CefV8ValueList dispatch_args;
      dispatch_args.push_back(CefV8Value::CreateString(args ? args->GetString(0) : CefString()));
      dispatch_args.push_back(CefV8Value::CreateString(args ? args->GetString(1) : CefString()));
      dispatch->ExecuteFunction(native_bridge, dispatch_args);
      handled = true;
    } while (false);

    context->Exit();
    return handled;
  }
}
