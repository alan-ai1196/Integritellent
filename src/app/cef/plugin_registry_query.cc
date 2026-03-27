#include "app/cef/plugin_registry_query.h"

namespace aw
{

  IpcResponse BuildPluginRegistryQueryResponse(const PluginRegistryQueryDeps &deps)
  {
    std::vector<integrations::PluginManifest> manifests;
    std::string load_err;
    if (!integrations::LoadPluginRegistrySnapshot(&manifests, &load_err))
    {
      return ErrorResponse(500, load_err.empty() ? "failed to load plugins" : load_err);
    }

    auto settings = deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
    bool settings_changed = false;
    nlohmann::json resp;
    resp["ok"] = true;
    resp["plugins"] = nlohmann::json::array();
    for (const auto &manifest : manifests)
    {
      auto row = integrations::PluginManifestToJson(manifest);
      row["settings_values"] =
          deps.ensure_plugin_settings_values ? deps.ensure_plugin_settings_values(&settings, manifest, &settings_changed)
                                             : nlohmann::json::object();
      resp["plugins"].push_back(std::move(row));
    }
    if (settings_changed && deps.write_ui_settings)
    {
      std::string write_err;
      if (!deps.write_ui_settings(settings, &write_err))
      {
        return ErrorResponse(500, write_err.empty() ? "failed to persist plugin settings" : write_err);
      }
      resp["warning"] = "plugin settings were normalized to manifest defaults";
    }

    return OkResponse(resp);
  }

} // namespace aw
