#pragma once

#include <filesystem>
#include <functional>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct StorageGcCommandDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<nlohmann::json(const std::filesystem::path &appdata_dir)> build_storage_usage_json;
  };

  IpcResponse BuildStorageGcCommandResponse(const nlohmann::json &input,
                                            const StorageGcCommandDeps &deps);

} // namespace aw
