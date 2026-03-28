#pragma once

#include <functional>
#include <string>

#include "nlohmann/json.hpp"

namespace aw::shell_api
{

  class IDevtoolsHost
  {
  public:
    using ResultCallback =
        std::function<void(bool ok, const nlohmann::json &payload, const std::string &error)>;

    virtual ~IDevtoolsHost() = default;

    virtual void Execute(const std::string &method,
                         const nlohmann::json &params,
                         ResultCallback callback) = 0;
    virtual void Detach() = 0;
  };

} // namespace aw::shell_api
