#pragma once

#include <functional>
#include <map>
#include <string>

#include "include/cef_browser.h"
#include "include/cef_devtools_message_observer.h"
#include "nlohmann/json.hpp"

namespace aw::bridge {

// Wraps ExecuteDevToolsMethod and returns method results asynchronously.
class DevToolsClient final : public CefDevToolsMessageObserver {
 public:
  using ResultCallback =
      std::function<void(bool ok, const nlohmann::json& payload, const std::string& error)>;

  explicit DevToolsClient(CefRefPtr<CefBrowser> browser);
  ~DevToolsClient() override;

  DevToolsClient(const DevToolsClient&) = delete;
  DevToolsClient& operator=(const DevToolsClient&) = delete;

  // Executes a DevTools protocol method. Callback receives:
  // - ok=true  -> payload is the result object
  // - ok=false -> error is filled, payload may be empty
  void Execute(const std::string& method, const nlohmann::json& params, ResultCallback cb);

  // CefDevToolsMessageObserver
  void OnDevToolsMethodResult(CefRefPtr<CefBrowser> browser,
                              int message_id,
                              bool success,
                              CefRefPtr<CefDictionaryValue> result) override;
  void OnDevToolsEvent(CefRefPtr<CefBrowser> browser,
                       const CefString& method,
                       CefRefPtr<CefDictionaryValue> params) override;
  void OnDevToolsAgentAttached(CefRefPtr<CefBrowser> browser) override;
  void OnDevToolsAgentDetached(CefRefPtr<CefBrowser> browser) override;

 private:
  CefRefPtr<CefBrowser> browser_;
  int next_message_id_ = 1;

  std::map<int, ResultCallback> pending_;

  IMPLEMENT_REFCOUNTING(DevToolsClient);
};

}  // namespace aw::bridge
