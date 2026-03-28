#pragma once

#include <functional>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct UiSettingsQueryDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<std::string(std::string)> normalize_render_backend;
    std::function<bool(const std::string &value)> is_valid_render_backend;
    std::function<nlohmann::json(const nlohmann::json &settings)> build_storage_governance_json;
    std::function<std::string()> get_effective_render_backend_from_command_line;
    std::function<bool()> dx12_runtime_present;
    std::function<std::string()> get_recommended_render_backend;
  };

  IpcResponse BuildUiSettingsQueryResponse(const UiSettingsQueryDeps &deps);

} // namespace aw
