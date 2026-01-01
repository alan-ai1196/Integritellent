#include "bridge/interactables.h"

#include <unordered_set>

#include "util/hash.h"

namespace aw::bridge {
namespace {

std::string NormalizeRole(std::string role) {
  for (auto& c : role) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return role;
}

bool IsInteractableRole(const std::string& role) {
  static const std::unordered_set<std::string> k = {
      "button",      "link",      "textbox",   "checkbox",   "combobox",
      "radiobutton", "menuitem",  "switch",    "tab",        "slider",
      "spinbutton",
  };
  return k.contains(role);
}

std::string KindFromRole(const std::string& role) {
  if (role == "button") return "button";
  if (role == "link") return "link";
  if (role == "textbox") return "textbox";
  if (role == "checkbox") return "checkbox";
  return "other";
}

std::vector<std::string> RiskTagsFromName(const std::string& name) {
  std::string lower = name;
  for (auto& c : lower) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }

  std::vector<std::string> tags;
  if (lower.find("pay") != std::string::npos || lower.find("checkout") != std::string::npos ||
      lower.find("transfer") != std::string::npos) {
    tags.push_back("high_risk_semantic");
  }
  return tags;
}

std::string GetAxStringValue(const nlohmann::json& node,
                             const char* field_name,
                             const char* subfield) {
  if (!node.contains(field_name)) return "";
  const auto& field = node.at(field_name);
  if (field.is_object() && field.contains(subfield) && field.at(subfield).is_string()) {
    return field.at(subfield).get<std::string>();
  }
  return "";
}

}  // namespace

void to_json(nlohmann::json& j, const Interactable& v) {
  j = nlohmann::json{
      {"element_id", v.element_id},
      {"role", v.role},
      {"name", v.name},
      {"kind", v.kind},
      {"risk_tags", v.risk_tags},
  };
}

std::vector<Interactable> ExtractInteractables(const std::string& origin,
                                               const nlohmann::json& nodes) {
  std::vector<Interactable> out;
  if (!nodes.is_array()) {
    return out;
  }

  int idx = 0;
  for (const auto& node : nodes) {
    if (!node.is_object()) continue;
    auto role = NormalizeRole(GetAxStringValue(node, "role", "value"));
    auto name = GetAxStringValue(node, "name", "value");
    if (role.empty() || name.empty()) continue;
    if (!IsInteractableRole(role)) continue;

    Interactable v;
    v.role = role;
    v.name = name;
    v.kind = KindFromRole(role);
    v.risk_tags = RiskTagsFromName(name);

    const std::string stable_key =
        origin + "|" + v.role + "|" + v.name + "|" + std::to_string(idx++);
    v.element_id = util::StableHashHex(stable_key);

    out.push_back(std::move(v));
  }
  return out;
}

}  // namespace aw::bridge
