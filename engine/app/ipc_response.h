#pragma once

#include <string>

#include "nlohmann/json.hpp"

namespace aw
{

  struct IpcResponse
  {
    bool ok = false;
    int error_code = 500;
    std::string payload;
    std::string error;
  };

  IpcResponse OkResponse(const nlohmann::json &resp);
  IpcResponse ErrorResponse(int code, std::string message);

} // namespace aw
