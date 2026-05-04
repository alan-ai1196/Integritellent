#include "cef-shell/plugin_invoke_capabilities.h"

#include "app/capability_registry_support.h"
#include "app/settings_update_capabilities.h"
#include "integrations/plugin_runtime.h"

namespace aw
{
  namespace
  {

    bool InvokePluginCommandCapability(const nlohmann::json &input,
                                       nlohmann::json *out,
                                       std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "plugin command result output is null";
        }
        return false;
      }
      const auto plugin_id = input.value("plugin_id", "");
      const auto command_id = input.value("command_id", "");
      if (plugin_id.empty() || command_id.empty())
      {
        if (error)
        {
          *error = "plugin_id and command_id are required";
        }
        return false;
      }

      return integrations::ResolvePluginCommandInvocation(
          plugin_id,
          command_id,
          input,
          out,
          error);
    }

  } // namespace

  PluginCapabilityInvokeResult TryHandlePluginCapabilityInvoke(
      const std::string &capability_id,
      const nlohmann::json &input,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const CapabilityHandlerDeps &deps,
      const PluginCapabilityInvokeDeps &invoke_deps)
  {
    PluginCapabilityInvokeResult output;

    if (capability_id == "builtin.plugin.settings.update")
    {
      output.handled = true;
      integrations::SettingsDescriptor settings_descriptor;
      std::string settings_err;
      if (!integrations::ResolvePluginSettingsDescriptor(
              input.value("plugin_id", std::string()),
              &settings_descriptor,
              &settings_err))
      {
        output.error_code = 400;
        output.invoke_error = settings_err.empty() ? std::optional<std::string>("plugin settings descriptor not found")
                                                   : std::optional<std::string>(settings_err);
        return output;
      }
      if (!invoke_deps.enforce_policy_subject_decision(
              "capability.invoke.plugin_settings",
              aw::engine::policy::MakePolicySubjectDescriptor(
                  settings_descriptor,
                  "settings_write",
                  input.value("scope", std::string("plugin"))),
              params,
              deps,
              callback))
      {
        output.should_return = true;
        return output;
      }
      std::string update_err;
      output.ok = UpdatePluginSettingsCapability(input, deps, &output.result, &update_err);
      if (!output.ok)
      {
        output.error_code = 400;
        output.invoke_error = update_err.empty() ? std::optional<std::string>("plugin settings update failed")
                                                 : std::optional<std::string>(update_err);
      }
      return output;
    }

    if (capability_id == "builtin.plugin.command.invoke")
    {
      output.handled = true;
      integrations::CommandDescriptor command_descriptor;
      std::string command_err;
      if (!integrations::ResolvePluginCommandDescriptor(
              input.value("plugin_id", std::string()),
              input.value("command_id", std::string()),
              &command_descriptor,
              &command_err))
      {
        output.error_code = 400;
        output.invoke_error = command_err.empty() ? std::optional<std::string>("plugin command descriptor not found")
                                                  : std::optional<std::string>(command_err);
        return output;
      }
      if (!invoke_deps.enforce_policy_subject_decision(
              "capability.invoke.plugin_command",
              aw::engine::policy::MakePolicySubjectDescriptor(command_descriptor),
              params,
              deps,
              callback))
      {
        output.should_return = true;
        return output;
      }
        if (command_descriptor.command_kind == aw::engine::contracts::CommandKind::kInvokeCapability &&
          !command_descriptor.target_ref.empty())
      {
        aw::engine::runtime::CapabilityRegistry nested_registry;
        aw::engine::contracts::CapabilityDescriptor nested_descriptor;
        std::string nested_err;
        if (!ResolveCapabilityDescriptor(command_descriptor.target_ref,
                                         &nested_registry,
                                         &nested_descriptor,
                                         &nested_err))
        {
          output.error_code = 404;
          output.invoke_error =
              nested_err.empty() ? std::optional<std::string>("plugin command target capability not found")
                                 : std::optional<std::string>(nested_err);
          return output;
        }
        if (!invoke_deps.enforce_policy_decision(
                "capability.invoke.plugin_command.target",
                nested_descriptor,
                params,
                deps,
                callback))
        {
          output.should_return = true;
          return output;
        }
      }

      std::string invoke_cmd_err;
      output.ok = InvokePluginCommandCapability(input, &output.result, &invoke_cmd_err);
      if (!output.ok)
      {
        output.error_code = 400;
        output.invoke_error = invoke_cmd_err.empty() ? std::optional<std::string>("plugin command invoke failed")
                                                     : std::optional<std::string>(invoke_cmd_err);
      }
      return output;
    }

    if (capability_id == "builtin.plugin.context_action.invoke")
    {
      output.handled = true;
      integrations::ContextActionDescriptor action_descriptor;
      std::string action_err;
      if (!integrations::ResolvePluginContextActionDescriptor(
              input.value("plugin_id", std::string()),
              input.value("action_id", std::string()),
              &action_descriptor,
              &action_err))
      {
        output.error_code = 400;
        output.invoke_error = action_err.empty() ? std::optional<std::string>("plugin context action descriptor not found")
                                                 : std::optional<std::string>(action_err);
        return output;
      }
      if (!invoke_deps.enforce_policy_subject_decision(
              "capability.invoke.plugin_context_action",
              aw::engine::policy::MakePolicySubjectDescriptor(action_descriptor),
              params,
              deps,
              callback))
      {
        output.should_return = true;
        return output;
      }

      if (!action_descriptor.command_ref.empty())
      {
        integrations::CommandDescriptor command_descriptor;
        std::string command_err;
        if (!integrations::ResolvePluginCommandDescriptor(
                action_descriptor.plugin_id,
                action_descriptor.command_ref,
                &command_descriptor,
                &command_err))
        {
          output.error_code = 400;
          output.invoke_error = command_err.empty() ? std::optional<std::string>("plugin context action command not found")
                                                    : std::optional<std::string>(command_err);
          return output;
        }
        if (!invoke_deps.enforce_policy_subject_decision(
                "capability.invoke.plugin_context_action.command",
                aw::engine::policy::MakePolicySubjectDescriptor(command_descriptor),
                params,
                deps,
                callback))
        {
          output.should_return = true;
          return output;
        }
        if (command_descriptor.command_kind == aw::engine::contracts::CommandKind::kInvokeCapability &&
            !command_descriptor.target_ref.empty())
        {
          aw::engine::runtime::CapabilityRegistry nested_registry;
          aw::engine::contracts::CapabilityDescriptor nested_descriptor;
          std::string nested_err;
          if (!ResolveCapabilityDescriptor(command_descriptor.target_ref,
                                           &nested_registry,
                                           &nested_descriptor,
                                           &nested_err))
          {
            output.error_code = 404;
            output.invoke_error =
                nested_err.empty() ? std::optional<std::string>("plugin context action target capability not found")
                                   : std::optional<std::string>(nested_err);
            return output;
          }
          if (!invoke_deps.enforce_policy_decision(
                  "capability.invoke.plugin_context_action.target",
                  nested_descriptor,
                  params,
                  deps,
                  callback))
          {
            output.should_return = true;
            return output;
          }
        }
      }
      else if (!action_descriptor.capability_ref.empty())
      {
        aw::engine::runtime::CapabilityRegistry nested_registry;
        aw::engine::contracts::CapabilityDescriptor nested_descriptor;
        std::string nested_err;
        if (!ResolveCapabilityDescriptor(action_descriptor.capability_ref,
                                         &nested_registry,
                                         &nested_descriptor,
                                         &nested_err))
        {
          output.error_code = 404;
          output.invoke_error =
              nested_err.empty() ? std::optional<std::string>("plugin context action target capability not found")
                                 : std::optional<std::string>(nested_err);
          return output;
        }
        if (!invoke_deps.enforce_policy_decision(
                "capability.invoke.plugin_context_action.target",
                nested_descriptor,
                params,
                deps,
                callback))
        {
          output.should_return = true;
          return output;
        }
      }

      std::string invoke_action_err;
      output.ok = integrations::ResolvePluginContextActionInvocation(
          input.value("plugin_id", std::string()),
          input.value("action_id", std::string()),
          input,
          &output.result,
          &invoke_action_err);
      if (!output.ok)
      {
        output.error_code = 400;
        output.invoke_error = invoke_action_err.empty() ? std::optional<std::string>("plugin context action invoke failed")
                                                        : std::optional<std::string>(invoke_action_err);
      }
      return output;
    }

    return output;
  }

} // namespace aw
