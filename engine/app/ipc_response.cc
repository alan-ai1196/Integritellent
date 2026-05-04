#include "app/ipc_response.h"

#include <utility>

#include "util/json_canon.h"

namespace aw
{

  IpcResponse OkResponse(const nlohmann::json &resp)
  {
    IpcResponse out;
    out.ok = true;
    out.payload = util::DumpCanonical(resp);
    return out;
  }

  IpcResponse ErrorResponse(int code, std::string message)
  {
    IpcResponse out;
    out.ok = false;
    out.error_code = code;
    out.error = std::move(message);
    return out;
  }

} // namespace aw
