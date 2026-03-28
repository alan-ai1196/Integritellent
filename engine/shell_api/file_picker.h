#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace aw::shell_api
{

  struct FilePickerOptions
  {
    std::string title;
    std::vector<std::string> filters;
  };

  class IFilePicker
  {
  public:
    virtual ~IFilePicker() = default;

    virtual std::optional<std::filesystem::path> PickFile(const FilePickerOptions &options) = 0;
    virtual std::optional<std::filesystem::path> PickFolder(const FilePickerOptions &options) = 0;
    virtual std::optional<std::filesystem::path> PickSavePath(const FilePickerOptions &options) = 0;
  };

} // namespace aw::shell_api
