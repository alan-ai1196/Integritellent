#include "policy/policy_decision.h"

#include <algorithm>
#include <unordered_set>

namespace aw::engine::policy
{
  namespace
  {

    std::vector<std::string> NormalizePermissions(std::optional<std::vector<std::string>> value,
                                                  const std::vector<std::string> &fallback)
    {
      return value.has_value() ? *value : fallback;
    }

    std::vector<std::string> IntersectPermissions(const std::vector<std::string> &lhs,
                                                  const std::vector<std::string> &rhs)
    {
      std::unordered_set<std::string> rhs_set(rhs.begin(), rhs.end());
      std::vector<std::string> out;
      for (const auto &entry : lhs)
      {
        if (rhs_set.contains(entry))
        {
          out.push_back(entry);
        }
      }
      return out;
    }

    bool Contains(const std::vector<std::string> &values, const std::string &target)
    {
      return std::find(values.begin(), values.end(), target) != values.end();
    }

    bool HasWriteLikeSideEffect(const std::vector<std::string> &side_effects)
    {
      return std::any_of(
          side_effects.begin(),
          side_effects.end(),
          [](const std::string &effect)
          {
            return effect == "local_state_write" ||
                   effect == "workspace_write" ||
                   effect == "settings_write" ||
                   effect == "storage_write" ||
                   effect == "artifact_generation" ||
                   effect == "collab_write" ||
                   effect == "policy_write" ||
                   effect == "env_state_write" ||
                   effect == "env_policy";
          });
    }

    bool IsHighRisk(const std::vector<std::string> &side_effects)
    {
      return std::any_of(
          side_effects.begin(),
          side_effects.end(),
          [](const std::string &effect)
          {
            return effect == "governance_sensitive" ||
                   effect == "audit_sensitive" ||
                   effect == "env_state_write" ||
                   effect == "env_policy" ||
                   effect == "policy_write" ||
                   effect == "external_system_write";
          });
    }

    std::vector<std::string> DefaultActorGrants(const contracts::CapabilityDescriptor &descriptor,
                                                const PolicyRuntimeContext &context)
    {
      if (context.actor == "local_user" || context.actor == "system")
      {
        return descriptor.required_permissions;
      }
      if (context.actor.rfind("local_plugin:", 0) == 0 && context.declared_permissions.has_value())
      {
        return *context.declared_permissions;
      }
      return {};
    }

    bool IsStorageClassDeniedByDegradedMode(const std::string &storage_class)
    {
      return storage_class == "offline_assets" ||
             storage_class == "quick_resume_state" ||
             storage_class == "snapshots_workspace" ||
             storage_class == "snapshots_pane";
    }

  } // namespace

  PolicyDecision EvaluatePolicyDecision(const PolicySubjectDescriptor &descriptor,
                                        const PolicyRuntimeContext &context)
  {
    PolicyDecision decision;
    decision.allow = true;
    decision.required_confirmations = context.required_confirmations;
    decision.policy_refs_used = context.policy_refs_used;
    if (!descriptor.resolved_capability_ref.empty())
    {
      decision.resolved_capability_refs.push_back(descriptor.resolved_capability_ref);
    }
    decision.audit_mode = descriptor.audit_level;
    decision.storage_grant.allow = true;
    decision.storage_grant.allowed_classes = descriptor.storage_profile.allowed_classes;
    decision.storage_grant.persistence_mode = descriptor.storage_profile.persistence_mode;
    decision.storage_grant.quota_scope_hint = descriptor.storage_profile.quota_scope_hint;
    decision.storage_grant.gc_behavior = descriptor.storage_profile.gc_behavior;

    auto effective_permissions = NormalizePermissions(context.actor_grants, DefaultActorGrants(contracts::CapabilityDescriptor{
                                                                                                   .capability_id = descriptor.subject_id,
                                                                                                   .provider_kind = descriptor.provider_kind,
                                                                                                   .provider_id = descriptor.provider_id,
                                                                                                   .display_name = descriptor.subject_id,
                                                                                                   .description = descriptor.subject_id,
                                                                                                   .required_permissions = descriptor.required_permissions,
                                                                                                   .audit_level = descriptor.audit_level,
                                                                                                   .storage_profile = descriptor.storage_profile,
                                                                                                   .side_effect_profile = descriptor.side_effect_profile,
                                                                                               },
                                                                                               context));
    effective_permissions =
        IntersectPermissions(effective_permissions,
                             NormalizePermissions(context.policy_allows, effective_permissions));
    effective_permissions =
        IntersectPermissions(effective_permissions,
                             NormalizePermissions(context.context_overrides, effective_permissions));
    if (context.actor.rfind("local_plugin:", 0) == 0 && context.declared_permissions.has_value())
    {
      effective_permissions =
          IntersectPermissions(effective_permissions, *context.declared_permissions);
    }
    decision.effective_permissions = effective_permissions;

    for (const auto &permission : descriptor.required_permissions)
    {
      if (!Contains(effective_permissions, permission))
      {
        decision.allow = false;
        decision.denial_reasons.push_back("missing required permission: " + permission);
      }
    }

    const bool has_write_like_side_effect = HasWriteLikeSideEffect(descriptor.side_effect_profile);
    if (has_write_like_side_effect && decision.audit_mode == contracts::AuditLevel::kNone)
    {
      decision.allow = false;
      decision.denial_reasons.push_back("audit_level none is invalid for side-effecting capability");
    }
    if (IsHighRisk(descriptor.side_effect_profile) &&
        decision.audit_mode != contracts::AuditLevel::kRequired &&
        decision.audit_mode != contracts::AuditLevel::kFull)
    {
      decision.allow = false;
      decision.denial_reasons.push_back("audit_level below full for high-risk capability");
    }
    if (decision.audit_mode != contracts::AuditLevel::kNone && !context.audit_sink_available)
    {
      decision.allow = false;
      decision.denial_reasons.push_back("audit sink unavailable");
    }

    if (context.persistent_write_requested)
    {
      if (descriptor.storage_profile.persistence_mode == contracts::PersistenceMode::kNone ||
          descriptor.storage_profile.allowed_classes.empty())
      {
        decision.allow = false;
        decision.storage_grant.allow = false;
        decision.denial_reasons.push_back("persistent write requested without storage_profile grant");
      }
      if (!context.storage_governance_writable)
      {
        decision.allow = false;
        decision.storage_grant.allow = false;
        decision.denial_reasons.push_back("storage governance denied write");
      }
    }

    if (!context.requested_storage_classes.empty())
    {
      for (const auto &storage_class : context.requested_storage_classes)
      {
        if (!Contains(descriptor.storage_profile.allowed_classes, storage_class))
        {
          decision.allow = false;
          decision.storage_grant.allow = false;
          decision.denial_reasons.push_back("storage class denied: " + storage_class);
        }
        if (context.storage_degraded_mode && IsStorageClassDeniedByDegradedMode(storage_class))
        {
          decision.allow = false;
          decision.storage_grant.allow = false;
          decision.denial_reasons.push_back("storage class blocked in degraded mode: " + storage_class);
        }
      }
    }

    return decision;
  }

  PolicyDecision EvaluatePolicyDecision(const contracts::CapabilityDescriptor &descriptor,
                                        const PolicyRuntimeContext &context)
  {
    auto decision = EvaluatePolicyDecision(MakePolicySubjectDescriptor(descriptor), context);
    if (!descriptor.capability_refs.empty())
    {
      decision.resolved_capability_refs = descriptor.capability_refs;
    }
    return decision;
  }

  nlohmann::json PolicyDecisionToJson(const PolicyDecision &decision)
  {
    return nlohmann::json{
        {"allow", decision.allow},
        {"denial_reasons", decision.denial_reasons},
        {"required_confirmations", decision.required_confirmations},
        {"effective_permissions", decision.effective_permissions},
           {"audit_mode", std::string(contracts::AuditLevelToString(decision.audit_mode))},
        {"storage_grant", nlohmann::json{
             {"allow", decision.storage_grant.allow},
             {"allowed_classes", decision.storage_grant.allowed_classes},
             {"persistence_mode", std::string(contracts::PersistenceModeToString(decision.storage_grant.persistence_mode))},
             {"quota_scope_hint", std::string(contracts::QuotaScopeHintToString(decision.storage_grant.quota_scope_hint))},
             {"gc_behavior", std::string(contracts::GcBehaviorToString(decision.storage_grant.gc_behavior))},
         }},
        {"resolved_capability_refs", decision.resolved_capability_refs},
        {"policy_refs_used", decision.policy_refs_used},
    };
  }

} // namespace aw::engine::policy
