#include "app/capability_registry_query.h"

#include "app/capability_registry_support.h"
#include "app/policy_runtime_support.h"
#include "contracts/discovery_report.h"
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

  } // namespace

  IpcResponse BuildCapabilityRegistryListResponse(const nlohmann::json &params,
                                                  const CapabilityHandlerDeps &deps)
  {
    aw::engine::runtime::CapabilityRegistry registry;
    std::string registry_err;
    if (!integrations::LoadCapabilityRegistry(&registry, &registry_err))
    {
      return ErrorResponse(
          500, registry_err.empty() ? "failed to build capability registry" : registry_err);
    }

    nlohmann::json resp;
    nlohmann::json items = nlohmann::json::array();
    size_t hidden_count = 0;
    std::map<std::string, int> provider_kind_buckets;
    std::map<std::string, int> audit_level_buckets;
    std::map<std::string, int> execution_mode_buckets;
    std::map<std::string, int> side_effect_buckets;
    for (const auto &descriptor : registry.List())
    {
      std::string decision_err;
      aw::engine::policy::PolicyDecision decision;
      if (!TryEvaluatePolicySubject(
              aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
              params,
              deps,
              &decision,
              &decision_err))
      {
        return ErrorResponse(
            500,
            decision_err.empty() ? "failed to evaluate capability discovery policy"
                                 : decision_err);
      }
      if (!decision.allow)
      {
        ++hidden_count;
        continue;
      }
      items.push_back(aw::engine::contracts::CapabilityDescriptorToJson(descriptor));
      provider_kind_buckets[std::string(aw::engine::contracts::ProviderKindToString(descriptor.provider_kind))] += 1;
      audit_level_buckets[std::string(aw::engine::contracts::AuditLevelToString(descriptor.audit_level))] += 1;
      for (const auto &mode : descriptor.execution_modes)
      {
        execution_mode_buckets[aw::engine::contracts::CanonicalExecutionModeBucketKey(mode)] += 1;
      }
      for (const auto &effect : descriptor.side_effect_profile)
      {
        side_effect_buckets[aw::engine::contracts::CanonicalSideEffectBucketKey(effect)] += 1;
      }
    }

    aw::engine::contracts::DiscoveryReport report;
    report.subject_kind = aw::engine::contracts::DiscoverySubjectKind::kCapability;
    report.total_count = static_cast<int>(registry.size());
    report.returned_count = static_cast<int>(items.size());
    report.visible_count = static_cast<int>(items.size());
    report.hidden_count = static_cast<int>(hidden_count);
    report.policy_filtered_count = static_cast<int>(hidden_count);
    report.subject_specific = nlohmann::json{
        {"execution_mode_buckets", BucketsToJson(execution_mode_buckets)},
        {"side_effect_buckets", BucketsToJson(side_effect_buckets)},
        {"provider_kind_buckets", BucketsToJson(provider_kind_buckets)},
        {"audit_level_buckets", BucketsToJson(audit_level_buckets)},
        {"missing_dependency_count", 0},
        {"unavailable_due_to_policy_count", static_cast<int>(hidden_count)},
        {"unavailable_due_to_storage_governance_count", 0},
    };
    if (hidden_count > 0)
    {
      aw::engine::contracts::AddDiscoverySummaryTag(
          &report,
          aw::engine::contracts::DiscoverySummaryTag::kPolicyFiltered);
      report.warnings.push_back(aw::engine::contracts::BuildDiscoveryWarning(
          aw::engine::contracts::DiscoveryWarningCode::kCapabilityPolicyFiltered,
          aw::engine::contracts::DiscoveryWarningSeverity::kInfo,
          static_cast<int>(hidden_count)));
    }
    std::string report_err;
    if (!aw::engine::contracts::ValidateDiscoveryReport(report, &report_err))
    {
      return ErrorResponse(
          500, report_err.empty() ? "invalid capability discovery report" : report_err);
    }
    resp = aw::engine::contracts::BuildDiscoveryResultJson(items, report);
    return OkResponse(resp);
  }

  IpcResponse BuildCapabilityRegistryGetResponse(const std::string &capability_id,
                                                 const nlohmann::json &params,
                                                 const CapabilityHandlerDeps &deps)
  {
    aw::engine::contracts::CapabilityDescriptor descriptor;
    std::string resolve_err;
    if (!ResolveCapabilityDescriptor(capability_id, &descriptor, &resolve_err))
    {
      return ErrorResponse(404, resolve_err.empty() ? "capability not found" : resolve_err);
    }

    std::string decision_err;
    aw::engine::policy::PolicyDecision decision;
    if (!TryEvaluatePolicySubject(
            aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
            params,
            deps,
            &decision,
            &decision_err))
    {
      return ErrorResponse(
          500,
          decision_err.empty() ? "failed to evaluate capability discovery policy" : decision_err);
    }
    if (!decision.allow)
    {
      std::string denial = "policy denied";
      if (!decision.denial_reasons.empty())
      {
        denial += ": " + decision.denial_reasons.front();
      }
      return ErrorResponse(403, denial);
    }

    return OkResponse(nlohmann::json{
        {"ok", true},
        {"capability", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
    });
  }

} // namespace aw
