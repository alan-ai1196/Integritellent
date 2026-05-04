#pragma once

#include <string>

#include "app/capability_handler_deps.h"
#include "policy/policy_decision.h"
#include "policy/policy_subject_descriptor.h"

namespace aw
{

  aw::engine::policy::PolicyRuntimeContext BuildPolicyRuntimeContext(
      aw::engine::contracts::ProviderKind provider_kind,
      const std::string &provider_id,
      const nlohmann::json &params,
      const aw::engine::contracts::CapabilityStorageProfile &storage_profile,
      const CapabilityHandlerDeps &deps,
      std::string *error);

  bool TryEvaluatePolicySubject(const aw::engine::policy::PolicySubjectDescriptor &subject,
                                const nlohmann::json &params,
                                const CapabilityHandlerDeps &deps,
                                aw::engine::policy::PolicyDecision *out,
                                std::string *error);

} // namespace aw
