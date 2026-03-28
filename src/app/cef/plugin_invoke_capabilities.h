#pragma once

#include <functional>
#include <optional>
#include <string>

#include "app/cef/ipc_capability_handler.h"
#include "include/wrapper/cef_message_router.h"
#include "policy/policy_subject_descriptor.h"

namespace aw
{

  struct PluginCapabilityInvokeResult
  {
    bool handled = false;
    bool should_return = false;
    bool ok = false;
    nlohmann::json result = nlohmann::json::object();
    std::optional<int> error_code = std::nullopt;
    std::optional<std::string> invoke_error = std::nullopt;
  };

  struct PluginCapabilityInvokeDeps
  {
    std::function<bool(const std::string &source_method,
                       const aw::engine::policy::PolicySubjectDescriptor &subject,
                       const nlohmann::json &params,
                       const CapabilityHandlerDeps &deps,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        enforce_policy_subject_decision;
    std::function<bool(const std::string &source_method,
                       const aw::engine::contracts::CapabilityDescriptor &descriptor,
                       const nlohmann::json &params,
                       const CapabilityHandlerDeps &deps,
                       CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)>
        enforce_policy_decision;
  };

  PluginCapabilityInvokeResult TryHandlePluginCapabilityInvoke(
      const std::string &capability_id,
      const nlohmann::json &input,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const CapabilityHandlerDeps &deps,
      const PluginCapabilityInvokeDeps &invoke_deps);

} // namespace aw
