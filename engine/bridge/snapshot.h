#pragma once

#include <string>
#include <vector>

#include "bridge/interactables.h"
#include "nlohmann/json.hpp"

namespace aw::bridge {

struct Snapshot {
  std::string url;
  std::string origin;
  std::string title;
  std::string ax_tree_hash;
  std::vector<Interactable> interactables;
};

void to_json(nlohmann::json& j, const Snapshot& s);

// Returns "scheme://hostport" for a URL, or "" when no scheme separator exists.
std::string ExtractOriginFromUrl(const std::string& url);

// Builds a v0 Snapshot from Accessibility.getFullAXTree response payload.
// `ax_payload` is the method result dictionary (expects `ax_payload.nodes`).
Snapshot BuildSnapshotFromAxTree(const std::string& url,
                                 const std::string& title,
                                 const nlohmann::json& ax_payload);

}  // namespace aw::bridge
