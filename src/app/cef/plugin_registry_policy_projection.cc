#include "app/cef/plugin_registry_policy_projection.h"

#include "app/cef/policy_runtime_support.h"
#include "contracts/discovery_report.h"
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
    if (!result_payload->contains("items") || !result_payload->at("items").is_array())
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

    const auto normalized_plugin_ids =
        result_payload->value("normalized_plugin_ids", nlohmann::json::array());
    std::vector<std::string> settings_denied_plugin_ids;
    size_t permission_blocked_count = 0;
    size_t capability_count_total = 0;
    size_t command_count_total = 0;
    size_t pane_count_total = 0;
    size_t settings_schema_count_total = 0;
    size_t context_action_count_total = 0;
    size_t deprecated_count = 0;
    size_t disabled_count = 0;

    for (auto &plugin_row : (*result_payload)["items"])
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
      if (plugin_row.contains("commands") && plugin_row.at("commands").is_array())
      {
        command_count_total += plugin_row.at("commands").size();
      }
      if (plugin_row.contains("panes") && plugin_row.at("panes").is_array())
      {
        pane_count_total += plugin_row.at("panes").size();
      }
      if (plugin_row.contains("context_actions") && plugin_row.at("context_actions").is_array())
      {
        context_action_count_total += plugin_row.at("context_actions").size();
      }
      if (plugin_row.contains("capabilities") && plugin_row.at("capabilities").is_array())
      {
        capability_count_total += plugin_row.at("capabilities").size();
      }
      if (plugin_row.contains("settings") && plugin_row.at("settings").is_object())
      {
        settings_schema_count_total += 1;
      }
      const auto deprecation =
          plugin_row.value("deprecation", nlohmann::json::object());
      if (deprecation.is_object())
      {
        const auto status = deprecation.value("status", std::string("active"));
        if (status == "deprecated")
        {
          ++deprecated_count;
        }
        else if (status == "disabled")
        {
          ++disabled_count;
        }
      }
      if (plugin_row.contains("commands") && plugin_row.at("commands").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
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
            ++permission_blocked_count;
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
          ++permission_blocked_count;
        }
        plugin_row["commands"] = filtered;
      }
      if (plugin_row.contains("context_actions") && plugin_row.at("context_actions").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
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
            ++permission_blocked_count;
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
          ++permission_blocked_count;
        }
        plugin_row["context_actions"] = filtered;
      }
      if (plugin_row.contains("capabilities") && plugin_row.at("capabilities").is_array())
      {
        nlohmann::json filtered = nlohmann::json::array();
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
            ++permission_blocked_count;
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
            ++permission_blocked_count;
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
          ++permission_blocked_count;
        }
        plugin_row["capabilities"] = filtered;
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
        if (!settings_decision.allow)
        {
          plugin_row["settings_values"] = nlohmann::json::object();
          plugin_row["settings"] = nlohmann::json(nullptr);
          settings_denied_plugin_ids.push_back(plugin_id);
          ++permission_blocked_count;
        }
      }
    }

    aw::engine::contracts::DiscoveryReport report;
    report.subject_kind = "plugin";
    report.total_count = static_cast<int>(result_payload->at("items").size());
    report.returned_count = static_cast<int>(result_payload->at("items").size());
    report.visible_count = static_cast<int>(result_payload->at("items").size());
    report.hidden_count = 0;
    report.deprecated_count = static_cast<int>(deprecated_count);
    report.disabled_count = static_cast<int>(disabled_count);
    report.subject_specific = nlohmann::json{
        {"capability_count_total", static_cast<int>(capability_count_total)},
        {"command_count_total", static_cast<int>(command_count_total)},
        {"pane_count_total", static_cast<int>(pane_count_total)},
        {"settings_schema_count_total", static_cast<int>(settings_schema_count_total)},
        {"context_action_count_total", static_cast<int>(context_action_count_total)},
        {"manifest_invalid_count", 0},
        {"permission_blocked_count", static_cast<int>(permission_blocked_count)},
        {"dependency_missing_count", 0},
        {"shell_incompatible_count", 0},
        {"kernel_incompatible_count", 0},
    };
    if (permission_blocked_count > 0)
    {
      report.summary_tags.push_back("policy_filtered");
      report.warnings.push_back(aw::engine::contracts::DiscoveryWarning{
          .code = "plugin.permission_blocked",
          .severity = "info",
          .message = "Some plugin surfaces were filtered by policy.",
          .count = static_cast<int>(permission_blocked_count),
      });
    }
    if (!settings_denied_plugin_ids.empty())
    {
      report.summary_tags.push_back("settings_read_denied");
      report.warnings.push_back(aw::engine::contracts::DiscoveryWarning{
          .code = "plugin.settings_read_denied",
          .severity = "warning",
          .message = "Some plugin settings schemas were hidden because settings read was denied.",
          .count = static_cast<int>(settings_denied_plugin_ids.size()),
          .subject_refs = settings_denied_plugin_ids,
      });
    }
    if (normalized_plugin_ids.is_array() && !normalized_plugin_ids.empty())
    {
      std::vector<std::string> normalized_refs;
      for (const auto &entry : normalized_plugin_ids)
      {
        if (entry.is_string())
        {
          normalized_refs.push_back(entry.get<std::string>());
        }
      }
      report.summary_tags.push_back("settings_normalized");
      report.warnings.push_back(aw::engine::contracts::DiscoveryWarning{
          .code = "plugin.settings_normalized",
          .severity = "info",
          .message = "Some plugin settings were normalized to manifest defaults.",
          .count = static_cast<int>(normalized_refs.size()),
          .subject_refs = normalized_refs,
      });
    }
    std::string report_err;
    if (!aw::engine::contracts::ValidateDiscoveryReport(report, &report_err))
    {
      if (error)
      {
        *error = report_err.empty() ? "invalid plugin discovery report" : report_err;
      }
      return false;
    }
    (*result_payload)["report"] = aw::engine::contracts::DiscoveryReportToJson(report);
    result_payload->erase("normalized_plugin_ids");

    return true;
  }

} // namespace aw
