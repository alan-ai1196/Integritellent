#include "app/cef/capability_registry_query.h"

#include "app/cef/policy_runtime_support.h"
#include "integrations/plugin_runtime.h"

namespace aw
{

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
    resp["ok"] = true;
    resp["capabilities"] = nlohmann::json::array();
    size_t hidden_count = 0;
    for (const auto &descriptor : registry.List())
    {
      std::string decision_err;
      aw::engine::policy::PolicyDecision decision;
      if (!TryEvaluatePolicySubject(
              aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
              params,
              deps,
              &decision,
              &decision_err) ||
          !decision.allow)
      {
        ++hidden_count;
        continue;
      }
      resp["capabilities"].push_back(
          aw::engine::contracts::CapabilityDescriptorToJson(descriptor));
    }
    resp["visible_count"] = resp["capabilities"].size();
    resp["hidden_count"] = hidden_count;
    resp["policy_filtered"] = true;
    return OkResponse(resp);
  }

} // namespace aw
