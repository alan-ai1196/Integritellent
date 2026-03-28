#pragma once

#include <optional>
#include <string>
#include <vector>

#include "integrations/collab_runtime.h"

namespace aw::integrations
{

  bool StartCollabSession(const std::string &host_name,
                          const std::vector<std::string> &site_allowlist,
                          const std::vector<std::string> &site_denylist,
                          int64_t now_ms,
                          CollabSessionState *out,
                          std::string *error);

  bool PairCollabSession(const std::string &session_id,
                         const std::string &pairing_code,
                         int64_t now_ms,
                         CollabSessionState *out,
                         std::string *error);

  bool SetCollabSitePolicies(const std::string &session_id,
                             const std::optional<std::vector<std::string>> &site_allowlist,
                             const std::optional<std::vector<std::string>> &site_denylist,
                             int64_t now_ms,
                             CollabSessionState *out,
                             std::string *error);

  bool RequestCollabEnvAccess(const std::string &session_id,
                              const EnvAccessRequest &request,
                              int64_t now_ms,
                              EnvAccessDecision *decision,
                              CollabSessionState *session,
                              std::string *error);

  bool PushCollabEvent(const std::string &session_id,
                       const CollabEvent &event,
                       const std::string &source_role,
                       int64_t now_ms,
                       bool *overlay_applied,
                       CollabSessionState *session,
                       std::string *error);

} // namespace aw::integrations
