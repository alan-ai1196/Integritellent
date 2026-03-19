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

} // namespace aw::integrations
