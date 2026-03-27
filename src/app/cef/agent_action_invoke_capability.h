#pragma once

#include <functional>

#include "app/cef/ipc_capability_handler.h"
#include "app/cef/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{

  struct AgentActionInvokeCapabilityDeps
  {
    std::function<bool(const std::string &source_method,
                       const aw::engine::contracts::CapabilityDescriptor &descriptor,
                       const nlohmann::json &params,
                       const CapabilityHandlerDeps &deps,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        enforce_policy_decision;
    std::function<void(const std::string &capability_id,
                       const nlohmann::json &input,
                       const nlohmann::json &result,
                       bool ok,
                       std::optional<int> error_code,
                       std::optional<std::string> error,
                       std::optional<std::string> correlation_id,
                       std::optional<std::string> causation_id)>
        append_capability_invocation_audit;
  };

  bool TryHandleAgentActionInvokeCapability(
      const std::string &capability_id,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      IpcAsyncDeps async_deps,
      const CapabilityHandlerDeps &deps,
      const AgentActionInvokeCapabilityDeps &invoke_deps);

} // namespace aw
