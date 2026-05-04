#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "policy/policy_subject_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::policy
{

  struct PolicyStorageGrant
  {
    bool allow = true;
    std::vector<std::string> allowed_classes;
    contracts::PersistenceMode persistence_mode = contracts::PersistenceMode::kNone;
    contracts::QuotaScopeHint quota_scope_hint = contracts::QuotaScopeHint::kApp;
    contracts::GcBehavior gc_behavior = contracts::GcBehavior::kNone;
  };

  struct PolicyRuntimeContext
  {
    std::string actor = "local_user";
    std::optional<std::vector<std::string>> actor_grants;
    std::optional<std::vector<std::string>> policy_allows;
    std::optional<std::vector<std::string>> context_overrides;
    std::optional<std::vector<std::string>> declared_permissions;
    bool audit_sink_available = true;
    bool persistent_write_requested = false;
    std::vector<std::string> requested_storage_classes;
    bool storage_governance_writable = true;
    bool storage_degraded_mode = false;
    std::vector<std::string> required_confirmations;
    std::vector<std::string> policy_refs_used;
  };

  struct PolicyDecision
  {
    bool allow = false;
    std::vector<std::string> denial_reasons;
    std::vector<std::string> required_confirmations;
    std::vector<std::string> effective_permissions;
    contracts::AuditLevel audit_mode = contracts::AuditLevel::kBasic;
    PolicyStorageGrant storage_grant;
    std::vector<std::string> resolved_capability_refs;
    std::vector<std::string> policy_refs_used;
  };

  PolicyDecision EvaluatePolicyDecision(const contracts::CapabilityDescriptor &descriptor,
                                        const PolicyRuntimeContext &context);
  PolicyDecision EvaluatePolicyDecision(const PolicySubjectDescriptor &descriptor,
                                        const PolicyRuntimeContext &context);
  nlohmann::json PolicyDecisionToJson(const PolicyDecision &decision);

} // namespace aw::engine::policy
