#include "integrations/collab_command_service.h"

#include "integrations/collab_session_registry.h"

namespace aw::integrations
{

  bool StartCollabSession(const std::string &host_name,
                          const std::vector<std::string> &site_allowlist,
                          const std::vector<std::string> &site_denylist,
                          int64_t now_ms,
                          CollabSessionState *out,
                          std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "collab session output is null";
      }
      return false;
    }

    CollabSessionState session;
    session.session_id = GenerateSessionId();
    session.host_id = "host_local";
    session.host_name = host_name.empty() ? "Host" : host_name;
    session.pairing_code = GeneratePairingCode();
    session.paired = false;
    session.host_authoritative = true;
    session.updated_at_ms = now_ms;
    session.site_allowlist = site_allowlist;
    session.site_denylist = site_denylist;

    GlobalCollabSessionRegistry().Upsert(session);
    *out = std::move(session);
    return true;
  }

  bool PairCollabSession(const std::string &session_id,
                         const std::string &pairing_code,
                         int64_t now_ms,
                         CollabSessionState *out,
                         std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "collab session output is null";
      }
      return false;
    }
    if (session_id.empty() || pairing_code.empty())
    {
      if (error)
      {
        *error = "session_id and pairing_code are required";
      }
      return false;
    }
    if (!IsValidPairingCode(pairing_code))
    {
      if (error)
      {
        *error = "pairing code must be 6 digits";
      }
      return false;
    }

    auto session = GlobalCollabSessionRegistry().Find(session_id);
    if (!session)
    {
      if (error)
      {
        *error = "session not found";
      }
      return false;
    }
    if (session->pairing_code != pairing_code)
    {
      if (error)
      {
        *error = "pairing code mismatch";
      }
      return false;
    }
    session->paired = true;
    session->updated_at_ms = now_ms;
    GlobalCollabSessionRegistry().Upsert(*session);
    *out = std::move(*session);
    return true;
  }

  bool SetCollabSitePolicies(const std::string &session_id,
                             const std::optional<std::vector<std::string>> &site_allowlist,
                             const std::optional<std::vector<std::string>> &site_denylist,
                             int64_t now_ms,
                             CollabSessionState *out,
                             std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "collab session output is null";
      }
      return false;
    }
    if (session_id.empty())
    {
      if (error)
      {
        *error = "session_id is required";
      }
      return false;
    }

    auto session = GlobalCollabSessionRegistry().Find(session_id);
    if (!session)
    {
      if (error)
      {
        *error = "session not found";
      }
      return false;
    }
    if (site_allowlist)
    {
      session->site_allowlist = *site_allowlist;
    }
    if (site_denylist)
    {
      session->site_denylist = *site_denylist;
    }
    session->updated_at_ms = now_ms;
    GlobalCollabSessionRegistry().Upsert(*session);
    *out = std::move(*session);
    return true;
  }

  bool RequestCollabEnvAccess(const std::string &session_id,
                              const EnvAccessRequest &request,
                              int64_t now_ms,
                              EnvAccessDecision *decision,
                              CollabSessionState *session,
                              std::string *error)
  {
    if (!decision || !session)
    {
      if (error)
      {
        *error = "collab env access outputs are null";
      }
      return false;
    }
    if (session_id.empty() || request.pane_id.empty() || request.env_id.empty())
    {
      if (error)
      {
        *error = "session_id, pane_id, and env_id are required";
      }
      return false;
    }

    auto current = GlobalCollabSessionRegistry().Find(session_id);
    if (!current)
    {
      if (error)
      {
        *error = "session not found";
      }
      return false;
    }
    *decision = ResolveEnvAccess(*current, request);
    UpsertEnvGrant(&*current, request.pane_id, request.env_id, *decision, now_ms);
    GlobalCollabSessionRegistry().Upsert(*current);
    *session = std::move(*current);
    return true;
  }

  bool PushCollabEvent(const std::string &session_id,
                       const CollabEvent &event,
                       const std::string &source_role,
                       int64_t now_ms,
                       bool *overlay_applied,
                       CollabSessionState *session,
                       std::string *error)
  {
    if (!overlay_applied || !session)
    {
      if (error)
      {
        *error = "collab event outputs are null";
      }
      return false;
    }
    if (session_id.empty())
    {
      if (error)
      {
        *error = "session_id is required";
      }
      return false;
    }

    auto current = GlobalCollabSessionRegistry().Find(session_id);
    if (!current)
    {
      if (error)
      {
        *error = "session not found";
      }
      return false;
    }
    if (!current->paired)
    {
      if (error)
      {
        *error = "session not paired";
      }
      return false;
    }

    *overlay_applied = false;
    const auto grant_it = current->pane_env_grants.find(event.pane_id);
    const bool pane_read_only =
        grant_it != current->pane_env_grants.end() && grant_it->second.mode == "ro";
    if (source_role == "guest" && pane_read_only &&
        (event.type == "navigate" || event.type == "link_click"))
    {
      current->guest_overlay_urls[event.pane_id] = event.url;
      *overlay_applied = true;
    }
    else
    {
      std::string apply_err;
      if (!ApplyHostAuthoritativeEvent(&*current, event, &apply_err))
      {
        if (error)
        {
          *error = apply_err.empty() ? "collab event rejected" : apply_err;
        }
        return false;
      }
    }
    current->updated_at_ms = now_ms;
    GlobalCollabSessionRegistry().Upsert(*current);
    *session = std::move(*current);
    return true;
  }

} // namespace aw::integrations
