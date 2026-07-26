#include "bridge/snapshot.h"

#include <algorithm>
#include <vector>

#include "util/hash.h"

namespace aw::bridge {

std::string ExtractOriginFromUrl(const std::string& url) {
  const auto scheme_pos = url.find("://");
  if (scheme_pos == std::string::npos) {
    return "";
  }
  const auto rest = url.substr(scheme_pos + 3);
  const auto slash_pos = rest.find('/');
  const auto hostport = (slash_pos == std::string::npos) ? rest : rest.substr(0, slash_pos);
  return url.substr(0, scheme_pos + 3) + hostport;
}

namespace {

std::string ComputeAxTreeHash(const nlohmann::json& nodes) {
  if (!nodes.is_array()) {
    return util::StableHashHex("invalid");
  }
  std::vector<std::string> tokens;
  tokens.reserve(nodes.size());
  for (const auto& node : nodes) {
    if (!node.is_object()) continue;
    const auto role = node.value("role", nlohmann::json::object()).value("value", "");
    const auto name = node.value("name", nlohmann::json::object()).value("value", "");
    tokens.push_back(role + ":" + name);
  }
  std::sort(tokens.begin(), tokens.end());
  std::string buf;
  buf.reserve(tokens.size() * 16);
  for (const auto& t : tokens) {
    buf.append(t);
    buf.push_back(';');
  }
  return util::StableHashHex(buf);
}

}  // namespace

void to_json(nlohmann::json& j, const Snapshot& s) {
  j = nlohmann::json{
      {"url", s.url},
      {"origin", s.origin},
      {"title", s.title},
      {"ax_tree_hash", s.ax_tree_hash},
      {"interactables", s.interactables},
  };
}

Snapshot BuildSnapshotFromAxTree(const std::string& url,
                                 const std::string& title,
                                 const nlohmann::json& ax_payload) {
  Snapshot s;
  s.url = url;
  s.origin = ExtractOriginFromUrl(url);
  s.title = title;
  const auto nodes = ax_payload.value("nodes", nlohmann::json::array());
  s.ax_tree_hash = ComputeAxTreeHash(nodes);
  s.interactables = ExtractInteractables(s.origin, nodes);
  return s;
}

}  // namespace aw::bridge
