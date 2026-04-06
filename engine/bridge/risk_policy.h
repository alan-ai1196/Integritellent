#pragma once

#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::bridge {

struct RiskDecision {
  bool allowed = true;
  std::string reason;  // non-empty when denied
};

// MVP safe-mode policy:
// - Blocks high-risk semantics (payment/transfer etc).
// - Blocks click/type on denylisted origins unless allowlisted.
class RiskPolicy {
 public:
  bool safe_mode = true;
  bool safe_mode_override = false;  // UI can toggle with audit logging

  std::vector<std::string> origin_allowlist;
  std::vector<std::string> origin_denylist;

  RiskDecision Check(const std::string& origin,
                     const std::string& action_kind,
                     const nlohmann::json& action_params) const;
};

}  // namespace aw::bridge

