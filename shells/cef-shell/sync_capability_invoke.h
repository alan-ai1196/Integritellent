#pragma once

#include <optional>
#include <string>

#include "app/capability_handler_deps.h"
#include "app/collab_invoke_capabilities.h"
#include "cef-shell/plugin_invoke_capabilities.h"
#include "app/settings_update_capabilities.h"
#include "integrations/plugin_runtime.h"

namespace aw
{

  struct SyncCapabilityInvokeResult
  {
    bool handled = false;
    bool should_return = false;
    bool ok = false;
    nlohmann::json result = nlohmann::json::object();
    std::optional<int> error_code = std::nullopt;
    std::optional<std::string> invoke_error = std::nullopt;
  };

  inline SyncCapabilityInvokeResult TryHandleSyncCapabilityInvoke(
      const std::string &capability_id,
      const aw::engine::contracts::CapabilityDescriptor &descriptor,
      const nlohmann::json &input,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const CapabilityHandlerDeps &deps,
      const PluginCapabilityInvokeDeps &plugin_invoke_deps)
  {
    SyncCapabilityInvokeResult output;

    const auto plugin_invoke_result =
        TryHandlePluginCapabilityInvoke(
            capability_id, input, params, callback, deps, plugin_invoke_deps);
    if (plugin_invoke_result.handled)
    {
      output.handled = true;
      output.should_return = plugin_invoke_result.should_return;
      output.ok = plugin_invoke_result.ok;
      output.result = plugin_invoke_result.result;
      output.error_code = plugin_invoke_result.error_code;
      output.invoke_error = plugin_invoke_result.invoke_error;
      return output;
    }

    if (capability_id == "builtin.ui.settings.update")
    {
      output.handled = true;
      std::string update_err;
      output.ok = UpdateUiSettingsCapability(input, deps, &output.result, &update_err);
      if (!output.ok)
      {
        output.error_code = 400;
        output.invoke_error =
            update_err.empty() ? std::optional<std::string>("ui settings update failed")
                               : std::optional<std::string>(update_err);
      }
      return output;
    }

    const auto collab_invoke_result =
        TryHandleCollabCapabilityInvoke(capability_id, input, deps);
    if (collab_invoke_result.handled)
    {
      output.handled = true;
      output.ok = collab_invoke_result.ok;
      output.result = collab_invoke_result.result;
      output.error_code = collab_invoke_result.error_code;
      output.invoke_error = collab_invoke_result.invoke_error;
      return output;
    }

    if (descriptor.provider_kind == aw::engine::contracts::ProviderKind::kPlugin)
    {
      output.handled = true;
      std::string invoke_cap_err;
      output.ok = integrations::ResolvePluginCapabilityInvocation(
          capability_id, input, &output.result, &invoke_cap_err);
      if (!output.ok)
      {
        output.error_code = 400;
        output.invoke_error =
            invoke_cap_err.empty() ? std::optional<std::string>("plugin capability invoke failed")
                                   : std::optional<std::string>(invoke_cap_err);
      }
      return output;
    }

    return output;
  }

} // namespace aw
