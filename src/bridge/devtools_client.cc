#include "bridge/devtools_client.h"

#include "spdlog/spdlog.h"
#include "util/json.h"

namespace aw::bridge {

DevToolsClient::DevToolsClient(CefRefPtr<CefBrowser> browser) : browser_(std::move(browser)) {
  if (browser_ && browser_->GetHost()) {
    browser_->GetHost()->AddDevToolsMessageObserver(this);
  }
}

DevToolsClient::~DevToolsClient() {
  if (browser_ && browser_->GetHost()) {
    browser_->GetHost()->RemoveDevToolsMessageObserver(this);
  }
}

void DevToolsClient::Execute(const std::string& method,
                             const nlohmann::json& params,
                             ResultCallback cb) {
  if (!browser_ || !browser_->GetHost()) {
    cb(false, {}, "no browser host");
    return;
  }

  const int message_id = next_message_id_++;
  pending_.emplace(message_id, std::move(cb));

  auto dict = util::JsonToCefValue(params)->GetDictionary();
  const bool sent = browser_->GetHost()->ExecuteDevToolsMethod(message_id, method, dict);
  if (!sent) {
    auto it = pending_.find(message_id);
    if (it != pending_.end()) {
      auto cb2 = std::move(it->second);
      pending_.erase(it);
      cb2(false, {}, "ExecuteDevToolsMethod failed to send");
    }
  }
}

void DevToolsClient::OnDevToolsMethodResult(CefRefPtr<CefBrowser> /*browser*/,
                                            int message_id,
                                            bool success,
                                            CefRefPtr<CefDictionaryValue> result) {
  auto it = pending_.find(message_id);
  if (it == pending_.end()) {
    return;
  }
  auto cb = std::move(it->second);
  pending_.erase(it);

  if (!success) {
    cb(false, {}, "DevTools method failed");
    return;
  }

  auto v = CefValue::Create();
  v->SetDictionary(result);
  cb(true, util::CefValueToJson(v), "");
}

void DevToolsClient::OnDevToolsEvent(CefRefPtr<CefBrowser> /*browser*/,
                                     const CefString& /*method*/,
                                     CefRefPtr<CefDictionaryValue> /*params*/) {}

void DevToolsClient::OnDevToolsAgentAttached(CefRefPtr<CefBrowser> /*browser*/) {
  spdlog::info("DevTools agent attached");
}

void DevToolsClient::OnDevToolsAgentDetached(CefRefPtr<CefBrowser> /*browser*/) {
  spdlog::info("DevTools agent detached");
}

}  // namespace aw::bridge

