#pragma once

#include <filesystem>
#include <string>

namespace aw::shell_api
{

  class IExternalOpen
  {
  public:
    virtual ~IExternalOpen() = default;

    virtual bool OpenPath(const std::filesystem::path &path, std::string *error) = 0;
    virtual bool RevealPath(const std::filesystem::path &path, std::string *error) = 0;
    virtual bool OpenUrl(const std::string &url, std::string *error) = 0;
  };

} // namespace aw::shell_api
