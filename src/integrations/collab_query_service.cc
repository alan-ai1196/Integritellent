#include "integrations/collab_query_service.h"

#include "integrations/collab_runtime.h"
#include "integrations/collab_session_registry.h"

namespace aw::integrations
{

  nlohmann::json BuildCollabPeerDiscoveryPayload()
  {
    nlohmann::json resp = nlohmann::json::object();
    resp["mode"] = "lan_discovery";
    resp["peers"] = nlohmann::json::array();
    for (const auto &session : GlobalCollabSessionRegistry().List())
    {
      resp["peers"].push_back(nlohmann::json{
          {"session_id", session.session_id},
          {"host_name", session.host_name},
          {"host_id", session.host_id},
          {"pairing_required", true},
          {"host_authoritative", session.host_authoritative},
          {"updated_at_ms", session.updated_at_ms},
      });
    }
    return resp;
  }

  bool BuildCollabSessionStatePayload(const std::string &session_id,
                                      nlohmann::json *out,
                                      std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "collab session state output is null";
      }
      return false;
    }
    if (session_id.empty())
    {
      if (error)
      {
        *error = "session_id required";
      }
      return false;
    }

    const auto session = GlobalCollabSessionRegistry().Find(session_id);
    if (!session)
    {
      if (error)
      {
        *error = "session not found";
      }
      return false;
    }

    *out = SerializeCollabSessionState(*session);
    (*out)["transport"] = "lan-sim";
    return true;
  }

} // namespace aw::integrations
