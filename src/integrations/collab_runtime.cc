#include "integrations/collab_runtime.h"

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>

namespace aw::integrations {
namespace {

int64_t NowUnixMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string SanitizeScope(const std::string& scope) {
  if (scope == "persist") {
    return "persist";
  }
  if (scope == "session") {
    return "session";
  }
  return "once";
}

std::string SanitizeMode(const std::string& mode) {
  return mode == "rw" ? "rw" : "ro";
}

std::string ExtractHost(const std::string& url) {
  const auto scheme = url.find("://");
  if (scheme == std::string::npos) {
    return "";
  }
  const auto start = scheme + 3;
  const auto end = url.find('/', start);
  const auto hostport = end == std::string::npos ? url.substr(start)
                                                  : url.substr(start, end - start);
  const auto colon = hostport.find(':');
  return colon == std::string::npos ? hostport : hostport.substr(0, colon);
}

bool MatchHostRule(const std::vector<std::string>& rules, const std::string& host) {
  for (const auto& entry : rules) {
    if (entry.empty()) {
      continue;
    }
    if (host == entry) {
      return true;
    }
    if (host.size() > entry.size() &&
        host.compare(host.size() - entry.size(), entry.size(), entry) == 0) {
      return true;
    }
  }
  return false;
}

std::vector<std::string> ParseStringArray(const nlohmann::json& value) {
  std::vector<std::string> out;
  if (!value.is_array()) {
    return out;
  }
  for (const auto& entry : value) {
    if (entry.is_string()) {
      out.push_back(entry.get<std::string>());
    }
  }
  return out;
}

}  // namespace

std::string GeneratePairingCode() {
  std::random_device rd;
  std::mt19937 rng(rd());
  std::uniform_int_distribution<int> dist(0, 9);
  std::string out;
  out.reserve(6);
  for (int i = 0; i < 6; ++i) {
    out.push_back(static_cast<char>('0' + dist(rng)));
  }
  return out;
}

std::string GenerateSessionId() {
  std::random_device rd;
  std::mt19937_64 rng(rd());
  std::uniform_int_distribution<uint64_t> dist;
  std::ostringstream ss;
  ss << "collab_" << std::hex << static_cast<uint64_t>(NowUnixMs()) << "_"
     << dist(rng);
  return ss.str();
}

bool IsValidPairingCode(const std::string& code) {
  if (code.size() != 6) {
    return false;
  }
  for (const char ch : code) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}

CollabSessionState ParseCollabSessionState(const nlohmann::json& value) {
  CollabSessionState state;
  if (!value.is_object()) {
    return state;
  }
  state.session_id = value.value("session_id", std::string());
  state.host_id = value.value("host_id", std::string());
  state.host_name = value.value("host_name", std::string());
  state.pairing_code = value.value("pairing_code", std::string());
  state.paired = value.value("paired", false);
  state.host_authoritative = value.value("host_authoritative", true);
  state.updated_at_ms = value.value("updated_at_ms", 0ll);
  state.site_allowlist = ParseStringArray(value.value("site_allowlist", nlohmann::json::array()));
  state.site_denylist = ParseStringArray(value.value("site_denylist", nlohmann::json::array()));

  if (value.contains("panes") && value.at("panes").is_object()) {
    for (auto it = value.at("panes").begin(); it != value.at("panes").end(); ++it) {
      if (!it.value().is_object()) {
        continue;
      }
      CollabPaneState pane;
      pane.pane_id = it.value().value("pane_id", it.key());
      pane.url = it.value().value("url", std::string());
      pane.scroll_y = it.value().value("scroll_y", 0.0);
      if (it.value().contains("last_link_url") && it.value().at("last_link_url").is_string()) {
        pane.last_link_url = it.value().at("last_link_url").get<std::string>();
      }
      pane.updated_at_ms = it.value().value("updated_at_ms", 0ll);
      state.panes[it.key()] = std::move(pane);
    }
  }

  if (value.contains("guest_overlay_urls") && value.at("guest_overlay_urls").is_object()) {
    for (auto it = value.at("guest_overlay_urls").begin();
         it != value.at("guest_overlay_urls").end(); ++it) {
      if (it.value().is_string()) {
        state.guest_overlay_urls[it.key()] = it.value().get<std::string>();
      }
    }
  }

  auto parse_grant = [](const nlohmann::json& item) -> std::optional<EnvAccessGrant> {
    if (!item.is_object()) {
      return std::nullopt;
    }
    EnvAccessGrant grant;
    grant.env_id = item.value("env_id", std::string());
    if (grant.env_id.empty()) {
      return std::nullopt;
    }
    grant.scope = SanitizeScope(item.value("scope", std::string("once")));
    grant.mode = SanitizeMode(item.value("mode", std::string("ro")));
    grant.updated_at_ms = item.value("updated_at_ms", 0ll);
    return grant;
  };

  if (value.contains("pane_env_grants") && value.at("pane_env_grants").is_object()) {
    for (auto it = value.at("pane_env_grants").begin();
         it != value.at("pane_env_grants").end(); ++it) {
      const auto grant = parse_grant(it.value());
      if (grant) {
        state.pane_env_grants[it.key()] = *grant;
      }
    }
  }

  if (value.contains("session_env_grant")) {
    state.session_env_grant = parse_grant(value.at("session_env_grant"));
  }
  if (value.contains("persist_env_grant")) {
    state.persist_env_grant = parse_grant(value.at("persist_env_grant"));
  }

  return state;
}

nlohmann::json SerializeCollabSessionState(const CollabSessionState& state) {
  nlohmann::json out = nlohmann::json::object();
  out["session_id"] = state.session_id;
  out["host_id"] = state.host_id;
  out["host_name"] = state.host_name;
  out["pairing_code"] = state.pairing_code;
  out["paired"] = state.paired;
  out["host_authoritative"] = state.host_authoritative;
  out["updated_at_ms"] = state.updated_at_ms;
  out["site_allowlist"] = state.site_allowlist;
  out["site_denylist"] = state.site_denylist;

  out["panes"] = nlohmann::json::object();
  for (const auto& [pane_id, pane] : state.panes) {
    out["panes"][pane_id] = nlohmann::json{
        {"pane_id", pane.pane_id},
        {"url", pane.url},
        {"scroll_y", pane.scroll_y},
        {"last_link_url", pane.last_link_url ? nlohmann::json(*pane.last_link_url)
                                              : nlohmann::json(nullptr)},
        {"updated_at_ms", pane.updated_at_ms},
    };
  }

  out["guest_overlay_urls"] = nlohmann::json::object();
  for (const auto& [pane_id, url] : state.guest_overlay_urls) {
    out["guest_overlay_urls"][pane_id] = url;
  }

  auto grant_to_json = [](const EnvAccessGrant& grant) {
    return nlohmann::json{
        {"env_id", grant.env_id},
        {"scope", grant.scope},
        {"mode", grant.mode},
        {"updated_at_ms", grant.updated_at_ms},
    };
  };

  out["pane_env_grants"] = nlohmann::json::object();
  for (const auto& [pane_id, grant] : state.pane_env_grants) {
    out["pane_env_grants"][pane_id] = grant_to_json(grant);
  }
  out["session_env_grant"] = state.session_env_grant ? grant_to_json(*state.session_env_grant)
                                                     : nlohmann::json(nullptr);
  out["persist_env_grant"] = state.persist_env_grant ? grant_to_json(*state.persist_env_grant)
                                                     : nlohmann::json(nullptr);
  return out;
}

bool ApplyHostAuthoritativeEvent(CollabSessionState* state,
                                 const CollabEvent& event,
                                 std::string* error) {
  if (!state) {
    if (error) {
      *error = "session state is null";
    }
    return false;
  }
  if (event.pane_id.empty()) {
    if (error) {
      *error = "pane_id is required";
    }
    return false;
  }
  if ((event.type == "navigate" || event.type == "link_click") && event.url.empty()) {
    if (error) {
      *error = "url is required for navigate/link_click";
    }
    return false;
  }
  if ((event.type == "navigate" || event.type == "link_click") &&
      IsSiteBlocked(*state, event.url)) {
    if (error) {
      *error = "site blocked by collab policy";
    }
    return false;
  }

  auto& pane = state->panes[event.pane_id];
  if (pane.pane_id.empty()) {
    pane.pane_id = event.pane_id;
  }
  if (event.type == "navigate") {
    pane.url = event.url;
  } else if (event.type == "scroll") {
    pane.scroll_y = event.scroll_y;
  } else if (event.type == "link_click") {
    pane.url = event.url;
    pane.last_link_url = event.url;
  } else {
    if (error) {
      *error = "unsupported collab event type";
    }
    return false;
  }
  pane.updated_at_ms = event.ts_ms > 0 ? event.ts_ms : NowUnixMs();
  state->updated_at_ms = pane.updated_at_ms;
  return true;
}

bool IsSiteBlocked(const CollabSessionState& state, const std::string& url) {
  const auto host = ExtractHost(url);
  if (host.empty()) {
    return false;
  }
  if (!state.site_denylist.empty() && MatchHostRule(state.site_denylist, host)) {
    return true;
  }
  if (!state.site_allowlist.empty() && !MatchHostRule(state.site_allowlist, host)) {
    return true;
  }
  return false;
}

EnvAccessDecision ResolveEnvAccess(const CollabSessionState& state,
                                   const EnvAccessRequest& request) {
  EnvAccessDecision decision;
  decision.granted_scope = "once";
  decision.granted_mode = "ro";
  decision.overlay_write = true;

  // Explicit host confirmation can always escalate permissions.
  if (request.host_confirmed_upgrade) {
    decision.granted_scope = SanitizeScope(request.requested_scope);
    decision.granted_mode = SanitizeMode(request.requested_mode);
    decision.overlay_write = decision.granted_mode != "rw";
    return decision;
  }

  auto apply_grant = [&](const EnvAccessGrant& grant) {
    if (grant.env_id != request.env_id) {
      return false;
    }
    decision.granted_scope = SanitizeScope(grant.scope);
    decision.granted_mode = SanitizeMode(grant.mode);
    decision.overlay_write = decision.granted_mode != "rw";
    return true;
  };

  const auto pane_it = state.pane_env_grants.find(request.pane_id);
  if (pane_it != state.pane_env_grants.end() && apply_grant(pane_it->second)) {
    return decision;
  }
  if (state.persist_env_grant && apply_grant(*state.persist_env_grant)) {
    return decision;
  }
  if (state.session_env_grant && apply_grant(*state.session_env_grant)) {
    return decision;
  }

  // Default request path: only once+ro without explicit host confirmation.
  const auto requested_scope = SanitizeScope(request.requested_scope);
  const auto requested_mode = SanitizeMode(request.requested_mode);
  if (requested_scope != "once" || requested_mode == "rw") {
    return decision;
  }
  decision.granted_scope = requested_scope;
  decision.granted_mode = requested_mode;
  decision.overlay_write = decision.granted_mode != "rw";
  return decision;
}

void UpsertEnvGrant(CollabSessionState* state,
                    const std::string& pane_id,
                    const std::string& env_id,
                    const EnvAccessDecision& decision,
                    int64_t now_ms) {
  if (!state || pane_id.empty() || env_id.empty()) {
    return;
  }
  EnvAccessGrant grant;
  grant.env_id = env_id;
  grant.scope = SanitizeScope(decision.granted_scope);
  grant.mode = SanitizeMode(decision.granted_mode);
  grant.updated_at_ms = now_ms;
  state->pane_env_grants[pane_id] = grant;
  if (grant.scope == "session") {
    state->session_env_grant = grant;
  } else if (grant.scope == "persist") {
    state->persist_env_grant = grant;
  }
  state->updated_at_ms = now_ms;
}

}  // namespace aw::integrations
