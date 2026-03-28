#include "headless_shell_services.h"

namespace aw::shells::headless
{

  std::optional<std::filesystem::path> HeadlessFilePicker::PickFile(
      const shell_api::FilePickerOptions &options)
  {
    requests.push_back("file:" + options.title);
    return next_file;
  }

  std::optional<std::filesystem::path> HeadlessFilePicker::PickFolder(
      const shell_api::FilePickerOptions &options)
  {
    requests.push_back("folder:" + options.title);
    return next_folder;
  }

  std::optional<std::filesystem::path> HeadlessFilePicker::PickSavePath(
      const shell_api::FilePickerOptions &options)
  {
    requests.push_back("save:" + options.title);
    return next_save;
  }

  bool HeadlessExternalOpen::OpenPath(const std::filesystem::path &path, std::string *error)
  {
    if (path.empty())
    {
      if (error)
      {
        *error = "path required";
      }
      return false;
    }
    opened_paths.push_back(path);
    return true;
  }

  bool HeadlessExternalOpen::RevealPath(const std::filesystem::path &path, std::string *error)
  {
    if (path.empty())
    {
      if (error)
      {
        *error = "path required";
      }
      return false;
    }
    revealed_paths.push_back(path);
    return true;
  }

  bool HeadlessExternalOpen::OpenUrl(const std::string &url, std::string *error)
  {
    if (url.empty())
    {
      if (error)
      {
        *error = "url required";
      }
      return false;
    }
    opened_urls.push_back(url);
    return true;
  }

} // namespace aw::shells::headless
