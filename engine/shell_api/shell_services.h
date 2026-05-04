#pragma once

#include "shell_api/browser_surface.h"
#include "shell_api/external_open.h"
#include "shell_api/file_picker.h"
#include "shell_api/task_runner.h"
#include "shell_api/window_host.h"

namespace aw::shell_api
{

  class IShellServices
  {
  public:
    virtual ~IShellServices() = default;

    virtual IWindowHost *WindowHost() = 0;
    virtual IFilePicker *FilePicker() = 0;
    virtual IExternalOpen *ExternalOpen() = 0;
    virtual ITaskRunner *TaskRunner() = 0;
  };

} // namespace aw::shell_api
