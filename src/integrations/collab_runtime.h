#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::integrations {

struct CollabPaneState {
  std::string pane_id;
  std::string url;
  double scroll_y = 0.0;
  std::optional<std::string> last_link_url;
  int64_t updated_at_ms = 0;
};

struct EnvAccessGrant {
  std::string env_id;
  std::string scope = "once";  // once|session|persist
  std::string mode = "ro";     // ro|rw
  int64_t updated_at_ms = 0;
};

struct CollabSessionState {
  std::string session_id;
  std::string host_id;
  std::string host_name;
  std::string pairing_code;
  bool paired = false;
  bool host_authoritative = true;
  int64_t updated_at_ms = 0;
  std::unordered_map<std::string, CollabPaneState> panes;  // key: pane_id
  std::unordered_map<std::string, std::string> guest_overlay_urls;  // key: pane_id
  std::unordered_map<std::string, EnvAccessGrant> pane_env_grants;  // key: pane_id
  std::optional<EnvAccessGrant> session_env_grant;
  std::optional<EnvAccessGrant> persist_env_grant;
  std::vector<std::string> site_allowlist;
  std::vector<std::string> site_denylist;
};

struct CollabEvent {
  std::string type;  // navigate|scroll|link_click
  std::string pane_id;
  std::string url;
  double scroll_y = 0.0;
  int64_t ts_ms = 0;
};

struct EnvAccessRequest {
  std::string pane_id;
  std::string env_id;
  std::string requested_scope = "once";
  std::string requested_mode = "ro";
  bool host_confirmed_upgrade = false;
};

struct EnvAccessDecision {
  std::string granted_scope = "once";
  std::string granted_mode = "ro";
  bool overlay_write = true;
};

std::string GeneratePairingCode();
std::string GenerateSessionId();
bool IsValidPairingCode(const std::string& code);

CollabSessionState ParseCollabSessionState(const nlohmann::json& value);
nlohmann::json SerializeCollabSessionState(const CollabSessionState& state);

bool ApplyHostAuthoritativeEvent(CollabSessionState* state,
                                 const CollabEvent& event,
                                 std::string* error);

bool IsSiteBlocked(const CollabSessionState& state, const std::string& url);

EnvAccessDecision ResolveEnvAccess(const CollabSessionState& state,
                                   const EnvAccessRequest& request);

void UpsertEnvGrant(CollabSessionState* state,
                    const std::string& pane_id,
                    const std::string& env_id,
                    const EnvAccessDecision& decision,
                    int64_t now_ms);

}  // namespace aw::integrations

