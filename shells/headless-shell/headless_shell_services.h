#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "shell_api/shell_services.h"
#include "headless_task_runner.h"

namespace aw::shells::headless
{

  class HeadlessWindowHost final : public shell_api::IWindowHost
  {
  public:
    void ActivateWindow() override { activated = true; }
    void RequestClose() override { close_requested = true; }

    bool activated = false;
    bool close_requested = false;
  };

  class HeadlessFilePicker final : public shell_api::IFilePicker
  {
  public:
    std::optional<std::filesystem::path> PickFile(const shell_api::FilePickerOptions &options) override;
    std::optional<std::filesystem::path> PickFolder(const shell_api::FilePickerOptions &options) override;
    std::optional<std::filesystem::path> PickSavePath(const shell_api::FilePickerOptions &options) override;

    std::optional<std::filesystem::path> next_file;
    std::optional<std::filesystem::path> next_folder;
    std::optional<std::filesystem::path> next_save;
    std::vector<std::string> requests;
  };

  class HeadlessExternalOpen final : public shell_api::IExternalOpen
  {
  public:
    bool OpenPath(const std::filesystem::path &path, std::string *error) override;
    bool RevealPath(const std::filesystem::path &path, std::string *error) override;
    bool OpenUrl(const std::string &url, std::string *error) override;

    std::vector<std::filesystem::path> opened_paths;
    std::vector<std::filesystem::path> revealed_paths;
    std::vector<std::string> opened_urls;
  };

  class HeadlessShellServices final : public shell_api::IShellServices
  {
  public:
    shell_api::IWindowHost *WindowHost() override { return &window_host_; }
    shell_api::IFilePicker *FilePicker() override { return &file_picker_; }
    shell_api::IExternalOpen *ExternalOpen() override { return &external_open_; }
    shell_api::ITaskRunner *TaskRunner() override { return &task_runner_; }

    HeadlessWindowHost &window_host() { return window_host_; }
    HeadlessFilePicker &file_picker() { return file_picker_; }
    HeadlessExternalOpen &external_open() { return external_open_; }
    HeadlessTaskRunner &task_runner() { return task_runner_; }

  private:
    HeadlessWindowHost window_host_;
    HeadlessFilePicker file_picker_;
    HeadlessExternalOpen external_open_;
    HeadlessTaskRunner task_runner_;
  };

} // namespace aw::shells::headless
