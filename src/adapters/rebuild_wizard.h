#pragma once

#include <string>
#include <vector>

#include "bridge/interactables.h"
#include "nlohmann/json.hpp"

namespace aw::adapters {

struct RebuildRecommendation {
  aw::bridge::Interactable candidate;
  double score_total = 0.0;
  double score_role = 0.0;
  double score_name = 0.0;
};

struct RebuildRequest {
  std::string adapter_id;
  std::string element_name;
  std::string reason;
  nlohmann::json reason_detail;
  std::vector<aw::bridge::Interactable> candidates;
  std::vector<RebuildRecommendation> recommendations;
};

struct RebuildApplyRequest {
  std::string adapter_id;
  std::string element_name;
  std::string chosen_element_id;
};

// MVP: state & helpers for the semi-automatic REBUILD flow.
class RebuildWizard {
 public:
  nlohmann::json ToJson(const RebuildRequest& req) const;
};

}  // namespace aw::adapters
