#pragma once

#include <filesystem>
#include <functional>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct StorageGovernanceQueryDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<nlohmann::json(const std::filesystem::path &appdata_dir)> build_storage_usage_json;
  };

  IpcResponse BuildStorageGovernanceQueryResponse(const StorageGovernanceQueryDeps &deps);

} // namespace aw
