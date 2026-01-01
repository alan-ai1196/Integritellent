#pragma once

#include <string>
#include <vector>

#include "bridge/interactables.h"
#include "nlohmann/json.hpp"

namespace aw::adapters {

struct RebuildRequest {
  std::string adapter_id;
  std::string element_name;
  std::string reason;
  std::vector<aw::bridge::Interactable> candidates;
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

