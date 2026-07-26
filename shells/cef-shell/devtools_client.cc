#include "cef-shell/devtools_client.h"

#include "include/cef_parser.h"
#include "../../shells/cef-shell/cef_json.h"
#include "spdlog/spdlog.h"

namespace aw::bridge
{

  DevToolsClient::DevToolsClient(CefRefPtr<CefBrowser> browser) : browser_(std::move(browser))
  {
    if (browser_ && browser_->GetHost())
    {
      registration_ = browser_->GetHost()->AddDevToolsMessageObserver(this);
    }
  }

  DevToolsClient::~DevToolsClient()
  {
    spdlog::debug("DevToolsClient destroyed");
    Detach();
  }

  void DevToolsClient::Execute(const std::string &method,
                               const nlohmann::json &params,
                               ResultCallback cb)
  {
    if (!browser_ || !browser_->GetHost())
    {
      cb(false, {}, "no browser host");
      return;
    }

    const int message_id = next_message_id_++;
    pending_.emplace(message_id, std::move(cb));

    auto dict = shells::cef::JsonToCefValue(params)->GetDictionary();
    const bool sent = browser_->GetHost()->ExecuteDevToolsMethod(message_id, method, dict);
    if (!sent)
    {
      auto it = pending_.find(message_id);
      if (it != pending_.end())
      {
        auto cb2 = std::move(it->second);
        pending_.erase(it);
        cb2(false, {}, "ExecuteDevToolsMethod failed to send");
      }
    }
  }

  void DevToolsClient::Detach()
  {
    // Fail every pending callback before dropping the observer registration.
    // Callers such as diagnostics.getSnapshot hold router callbacks that must be
    // completed exactly once; silently dropping them trips DCHECK(!router_) in
    // debug builds and leaks permanently-pending router queries in release.
    auto pending = std::move(pending_);
    pending_.clear();
    for (auto &entry : pending)
    {
      if (entry.second)
      {
        entry.second(false, {}, "devtools detached");
      }
    }
    // Registration automatically unregisters when destroyed.
    registration_ = nullptr;
    browser_ = nullptr;
  }

  void DevToolsClient::OnDevToolsMethodResult(CefRefPtr<CefBrowser> /*browser*/,
                                              int message_id,
                                              bool success,
                                              const void *result,
                                              size_t result_size)
  {
    auto it = pending_.find(message_id);
    if (it == pending_.end())
    {
      return;
    }
    auto cb = std::move(it->second);
    pending_.erase(it);

    if (!success)
    {
      cb(false, {}, "DevTools method failed");
      return;
    }

    // Parse the result from raw JSON bytes
    if (result && result_size > 0)
    {
      std::string json_str(static_cast<const char *>(result), result_size);
      try
      {
        auto json_result = nlohmann::json::parse(json_str);
        cb(true, json_result, "");
      }
      catch (const std::exception &e)
      {
        cb(false, {}, std::string("Failed to parse result: ") + e.what());
      }
    }
    else
    {
      cb(true, nlohmann::json::object(), "");
    }
  }

  void DevToolsClient::OnDevToolsEvent(CefRefPtr<CefBrowser> /*browser*/,
                                       const CefString & /*method*/,
                                       const void * /*params*/,
                                       size_t /*params_size*/) {}

  void DevToolsClient::OnDevToolsAgentAttached(CefRefPtr<CefBrowser> /*browser*/)
  {
    spdlog::info("DevTools agent attached");
  }

  void DevToolsClient::OnDevToolsAgentDetached(CefRefPtr<CefBrowser> /*browser*/)
  {
    spdlog::info("DevTools agent detached");
  }

} // namespace aw::bridge
