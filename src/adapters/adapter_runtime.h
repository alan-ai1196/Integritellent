#pragma once

#include <functional>
#include <memory>
#include <string>

#include "adapters/adapter_store.h"
#include "bridge/devtools_client.h"
#include "bridge/risk_policy.h"
#include "include/cef_browser.h"
#include "nlohmann/json.hpp"

namespace aw::adapters {

struct RunResult {
  bool ok = false;
  std::string error;
  nlohmann::json payload;
};

struct RunOptions {
  int overall_timeout_ms = 120000;
  int step_timeout_ms = 15000;
};

// Executes an adapter state machine against a CEF browser.
// MVP: implementation lands in later steps.
class AdapterRuntime {
 public:
  using Callback = std::function<void(const RunResult&)>;

  AdapterRuntime(std::shared_ptr<AdapterStore> store,
                 CefRefPtr<CefBrowser> web_browser,
                 CefRefPtr<bridge::DevToolsClient> devtools,
                 bridge::RiskPolicy* risk_policy);

 void Run(const std::string& adapter_id,
          const std::string& start_url,
          Callback cb,
          RunOptions options = {});

 private:
  // Keeps the active run context alive for async callbacks.
  std::shared_ptr<void> active_ctx_;
  std::shared_ptr<AdapterStore> store_;
  CefRefPtr<CefBrowser> web_browser_;
  CefRefPtr<bridge::DevToolsClient> devtools_;
  bridge::RiskPolicy* risk_policy_ = nullptr;
};

}  // namespace aw::adapters
