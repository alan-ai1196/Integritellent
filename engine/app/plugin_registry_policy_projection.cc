#include "app/plugin_registry_policy_projection.h"

#include "app/capability_registry_support.h"
#include "app/policy_runtime_support.h"
#include "contracts/discovery_report.h"
#include "contracts/parse_semantics.h"
#include "integrations/plugin_runtime.h"

#include <map>

namespace aw
{
  namespace
  {

    nlohmann::json BucketsToJson(const std::map<std::string, int> &buckets)
    {
      nlohmann::json out = nlohmann::json::object();
      for (const auto &[key, value] : buckets)
      {
        out[key] = value;
      }
      return out;
    }

    bool ParseProjectionDeprecationStatus(const nlohmann::json &deprecation,
                                          aw::engine::contracts::DeprecationStatus *out,
                                          std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "projection deprecation.status output is null";
        }
        return false;
      }
      if (!deprecation.is_object())
      {
        if (error)
        {
          *error = "deprecation invalid; expected object";
        }
        return false;
      }

      std::string raw;
      const auto state = aw::engine::contracts::ReadContractStringField(
          deprecation,
          "status",
          &raw);
      if (state == aw::engine::contracts::ContractStringFieldState::kMissing)
      {
        *out = aw::engine::contracts::DeprecationStatus::kActive;
        return true;
      }
      if (state != aw::engine::contracts::ContractStringFieldState::kValid)
      {
        aw::engine::contracts::SetContractParseError(
            error,
            "deprecation.status",
            state,
            "active|deprecated|disabled");
        return false;
      }
      if (!aw::engine::contracts::TryParseDeprecationStatus(raw, out))
      {
        aw::engine::contracts::SetContractParseError(
            error,
            "deprecation.status",
            aw::engine::contracts::ContractStringFieldState::kInvalid,
            "active|deprecated|disabled");
        return false;
      }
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
    std::map<std::string, int> deprecation_status_buckets;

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
      const auto deprecation = plugin_row.value("deprecation", nlohmann::json::object());
      aw::engine::contracts::DeprecationStatus status = aw::engine::contracts::DeprecationStatus::kActive;
      if (!ParseProjectionDeprecationStatus(deprecation, &status, error))
      {
        return false;
      }
      deprecation_status_buckets[std::string(aw::engine::contracts::DeprecationStatusToString(status))] += 1;
      if (status == aw::engine::contracts::DeprecationStatus::kDeprecated)
      {
        ++deprecated_count;
      }
      else if (status == aw::engine::contracts::DeprecationStatus::kDisabled)
      {
        ++disabled_count;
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
          if (!TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err))
          {
            if (error)
            {
              *error = descriptor_err.empty() ? "failed to evaluate plugin command policy"
                                              : descriptor_err;
            }
            return false;
          }
          if (decision.allow)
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
          if (!TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err))
          {
            if (error)
            {
              *error = descriptor_err.empty()
                           ? "failed to evaluate plugin context action policy"
                           : descriptor_err;
            }
            return false;
          }
          if (decision.allow)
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
              descriptor_row.provider_kind != aw::engine::contracts::ProviderKind::kPlugin ||
              descriptor_row.provider_id != plugin_id)
          {
            ++permission_blocked_count;
            continue;
          }
          aw::engine::policy::PolicyDecision decision;
          if (!TryEvaluatePolicySubject(
                  aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                  params,
                  deps,
                  &decision,
                  &descriptor_err))
          {
            if (error)
            {
              *error = descriptor_err.empty()
                           ? "failed to evaluate plugin capability policy"
                           : descriptor_err;
            }
            return false;
          }
          if (decision.allow)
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
    report.subject_kind = aw::engine::contracts::DiscoverySubjectKind::kPlugin;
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
        {"deprecation_status_buckets", BucketsToJson(deprecation_status_buckets)},
    };
    if (permission_blocked_count > 0)
    {
      aw::engine::contracts::AddDiscoverySummaryTag(
          &report,
          aw::engine::contracts::DiscoverySummaryTag::kPolicyFiltered);
      report.warnings.push_back(aw::engine::contracts::BuildDiscoveryWarning(
          aw::engine::contracts::DiscoveryWarningCode::kPluginPermissionBlocked,
          aw::engine::contracts::DiscoveryWarningSeverity::kInfo,
          static_cast<int>(permission_blocked_count)));
    }
    if (!settings_denied_plugin_ids.empty())
    {
      aw::engine::contracts::AddDiscoverySummaryTag(
          &report,
          aw::engine::contracts::DiscoverySummaryTag::kSettingsReadDenied);
      report.warnings.push_back(aw::engine::contracts::BuildDiscoveryWarning(
          aw::engine::contracts::DiscoveryWarningCode::kPluginSettingsReadDenied,
          aw::engine::contracts::DiscoveryWarningSeverity::kWarning,
          static_cast<int>(settings_denied_plugin_ids.size()),
          settings_denied_plugin_ids));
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
      aw::engine::contracts::AddDiscoverySummaryTag(
          &report,
          aw::engine::contracts::DiscoverySummaryTag::kSettingsNormalized);
      report.warnings.push_back(aw::engine::contracts::BuildDiscoveryWarning(
          aw::engine::contracts::DiscoveryWarningCode::kPluginSettingsNormalized,
          aw::engine::contracts::DiscoveryWarningSeverity::kInfo,
          static_cast<int>(normalized_refs.size()),
          normalized_refs));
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
