#include "app/cef/plugin_registry_policy_projection.h"

#include "app/cef/policy_runtime_support.h"
#include "integrations/plugin_runtime.h"
#include "runtime/capability_registry.h"

namespace aw
{
  namespace
  {

    bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                     aw::engine::runtime::CapabilityRegistry *registry,
                                     aw::engine::contracts::CapabilityDescriptor *descriptor,
                                     std::string *error)
    {
      if (!registry || !descriptor)
      {
        if (error)
        {
          *error = "capability resolution output is null";
        }
        return false;
      }
      const auto found = registry->Find(capability_id);
      if (!found)
      {
        if (error)
        {
          *error = "capability not found";
        }
        return false;
      }
      *descriptor = *found;
      return true;
    }

  } // namespace

  bool ApplyPluginRegistryPolicyProjection(nlohmann::json *result_payload,
                                           const nlohmann::json &params,
                                           const CapabilityHandlerDeps &deps,
                                           std::string *error)
  {
    if (!result_payload)
    {
      if (error)
      {
        *error = "plugin registry payload output is null";
      }
      return false;
    }
    if (!result_payload->contains("plugins") || !result_payload->at("plugins").is_array())
    {
      return true;
    }

    aw::engine::runtime::CapabilityRegistry capability_registry;
    std::string registry_err;
    if (!integrations::LoadCapabilityRegistry(&capability_registry, &registry_err))
    {
      if (error)
      {
        *error = registry_err.empty() ? "failed to build capability registry" : registry_err;
      }
      return false;
    }

    for (auto &plugin_row : (*result_payload)["plugins"])
    {
      if (!plugin_row.is_object())
      {
        continue;
      }
      const auto plugin_id = plugin_row.value("plugin_id", std::string());
      if (plugin_id.empty())
      {
        continue;
      }
      nlohmann::json policy_summary = nlohmann::json{
          {"commands", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
          {"context_actions", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
          {"capabilities", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
      };
      if (plugin_row.contains("commands") && plugin_row.at("commands").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
        size_t hidden_count = 0;
        for (const auto &command_row : plugin_row.at("commands"))
        {
          if (!command_row.is_object())
          {
            continue;
          }
          const auto command_id = command_row.value("command_id", std::string());
          integrations::CommandDescriptor descriptor_row;
          std::string descriptor_err;
          if (!integrations::ResolvePluginCommandDescriptor(plugin_id, command_id, &descriptor_row, &descriptor_err))
          {
            ++hidden_count;
            continue;
          }
          aw::engine::policy::PolicyDecision decision;
          if (TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err) &&
              decision.allow)
          {
            filtered.push_back(command_row);
            continue;
          }
          ++hidden_count;
        }
        plugin_row["commands"] = filtered;
        policy_summary["commands"]["visible_count"] = filtered.size();
        policy_summary["commands"]["hidden_count"] = hidden_count;
      }
      if (plugin_row.contains("context_actions") && plugin_row.at("context_actions").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
        size_t hidden_count = 0;
        for (const auto &action_row : plugin_row.at("context_actions"))
        {
          if (!action_row.is_object())
          {
            continue;
          }
          const auto action_id = action_row.value("action_id", std::string());
          integrations::ContextActionDescriptor descriptor_row;
          std::string descriptor_err;
          if (!integrations::ResolvePluginContextActionDescriptor(plugin_id, action_id, &descriptor_row, &descriptor_err))
          {
            ++hidden_count;
            continue;
          }
          aw::engine::policy::PolicyDecision decision;
          if (TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err) &&
              decision.allow)
          {
            filtered.push_back(action_row);
            continue;
          }
          ++hidden_count;
        }
        plugin_row["context_actions"] = filtered;
        policy_summary["context_actions"]["visible_count"] = filtered.size();
        policy_summary["context_actions"]["hidden_count"] = hidden_count;
      }
      if (plugin_row.contains("capabilities") && plugin_row.at("capabilities").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
        size_t hidden_count = 0;
        for (const auto &capability_row : plugin_row.at("capabilities"))
        {
          if (!capability_row.is_object())
          {
            continue;
          }
          const auto plugin_capability_id =
              capability_row.value("capability_id", std::string());
          if (plugin_capability_id.empty())
          {
            ++hidden_count;
            continue;
          }
          aw::engine::contracts::CapabilityDescriptor descriptor_row;
          std::string descriptor_err;
          if (!ResolveCapabilityDescriptor(
                  plugin_capability_id,
                  &capability_registry,
                  &descriptor_row,
                  &descriptor_err) ||
              descriptor_row.provider_kind != "plugin" ||
              descriptor_row.provider_id != plugin_id)
          {
            ++hidden_count;
            continue;
          }
          aw::engine::policy::PolicyDecision decision;
          if (TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err) &&
              decision.allow)
          {
            filtered.push_back(capability_row);
            continue;
          }
          ++hidden_count;
        }
        plugin_row["capabilities"] = filtered;
        policy_summary["capabilities"]["visible_count"] = filtered.size();
        policy_summary["capabilities"]["hidden_count"] = hidden_count;
      }
      integrations::SettingsDescriptor settings_descriptor;
      std::string settings_err;
      if (integrations::ResolvePluginSettingsDescriptor(plugin_id, &settings_descriptor, &settings_err))
      {
        aw::engine::policy::PolicyDecision settings_decision;
        if (!TryEvaluatePolicySubject(
                aw::engine::policy::MakePolicySubjectDescriptor(
                    settings_descriptor,
                    "settings_read",
                    "plugin"),
                params,
                deps,
                &settings_decision,
                &settings_err))
        {
          settings_decision.allow = false;
          settings_decision.denial_reasons.push_back(
              settings_err.empty() ? "settings policy evaluation failed" : settings_err);
        }
        policy_summary["settings_read"] =
            aw::engine::policy::PolicyDecisionToJson(settings_decision);
        if (!settings_decision.allow)
        {
          plugin_row["settings_values"] = nlohmann::json::object();
        }
      }
      plugin_row["policy_summary"] = std::move(policy_summary);
    }

    return true;
  }

} // namespace aw
