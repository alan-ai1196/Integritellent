#include "bridge/risk_policy.h"

#include <algorithm>

namespace aw::bridge {
namespace {

bool OriginMatchesPrefix(const std::string& origin, const std::string& prefix) {
  if (prefix.empty()) {
    return false;
  }
  if (origin.size() < prefix.size()) {
    return false;
  }
  return std::equal(prefix.begin(), prefix.end(), origin.begin());
}

bool IsListed(const std::vector<std::string>& list, const std::string& origin) {
  for (const auto& entry : list) {
    if (OriginMatchesPrefix(origin, entry)) {
      return true;
    }
  }
  return false;
}

bool LooksHighRiskSemantic(const std::string& action_kind,
                           const nlohmann::json& action_params) {
  (void)action_params;
  // MVP heuristic: deny if caller explicitly tags as high-risk.
  if (action_kind == "pay" || action_kind == "transfer") {
    return true;
  }
  return false;
}

}  // namespace

RiskDecision RiskPolicy::Check(const std::string& origin,
                               const std::string& action_kind,
                               const nlohmann::json& action_params) const {
  if (!safe_mode) {
    return {};
  }
  if (safe_mode_override) {
    return {};
  }

  if (LooksHighRiskSemantic(action_kind, action_params)) {
    return {.allowed = false, .reason = "SAFE_MODE: high-risk semantic denied"};
  }

  const bool allowlisted = IsListed(origin_allowlist, origin);
  const bool denylisted = IsListed(origin_denylist, origin);
  if (!origin_allowlist.empty() && !allowlisted &&
      (action_kind == "click" || action_kind == "type")) {
    return {.allowed = false,
            .reason = "SAFE_MODE: automation only allowed on allowlisted origins"};
  }
  if (denylisted && !allowlisted &&
      (action_kind == "click" || action_kind == "type")) {
    return {.allowed = false,
            .reason = "SAFE_MODE: action denied on denylisted origin"};
  }

  return {};
}

}  // namespace aw::bridge
