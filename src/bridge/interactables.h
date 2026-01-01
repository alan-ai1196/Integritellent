#pragma once

#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::bridge {

struct Interactable {
  std::string element_id;
  std::string role;
  std::string name;
  std::string kind;  // v0: derived from role (button/link/textbox/...)
  std::vector<std::string> risk_tags;
};

void to_json(nlohmann::json& j, const Interactable& v);

// v0 extraction from Accessibility.getFullAXTree result.
// Expects `nodes` to be the "nodes" array from CDP.
std::vector<Interactable> ExtractInteractables(const std::string& origin,
                                               const nlohmann::json& nodes);

}  // namespace aw::bridge
