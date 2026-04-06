#pragma once

#include <string>

#include "nlohmann/json.hpp"

namespace aw::integrations
{

  nlohmann::json BuildCollabPeerDiscoveryPayload();
  bool BuildCollabSessionStatePayload(const std::string &session_id,
                                      nlohmann::json *out,
                                      std::string *error);

} // namespace aw::integrations
