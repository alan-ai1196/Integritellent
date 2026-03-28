#include "app/cef/plugin_registry_query.h"

#include "app/cef/plugin_registry_policy_projection.h"
#include "util/json.h"

namespace aw
{
  namespace
  {

    IpcResponse BuildPluginRegistryRawResponse(const PluginRegistryQueryDeps &deps)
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
      resp["items"] = nlohmann::json::array();
      resp["normalized_plugin_ids"] = nlohmann::json::array();
      for (const auto &manifest : manifests)
      {
        auto row = integrations::PluginManifestToJson(manifest);
        bool plugin_changed = false;
        row["settings_values"] =
            deps.ensure_plugin_settings_values ? deps.ensure_plugin_settings_values(&settings, manifest, &plugin_changed)
                                               : nlohmann::json::object();
        if (plugin_changed)
        {
          settings_changed = true;
          resp["normalized_plugin_ids"].push_back(manifest.plugin_id);
        }
        resp["items"].push_back(std::move(row));
      }
      if (settings_changed && deps.write_ui_settings)
      {
        std::string write_err;
        if (!deps.write_ui_settings(settings, &write_err))
        {
          return ErrorResponse(500, write_err.empty() ? "failed to persist plugin settings" : write_err);
        }
      }

      return OkResponse(resp);
    }

  } // namespace

  IpcResponse BuildPluginRegistryDiscoveryResponse(const nlohmann::json &params,
                                                   const PluginRegistryQueryDeps &query_deps,
                                                   const CapabilityHandlerDeps &capability_deps)
  {
    const auto response = BuildPluginRegistryRawResponse(query_deps);
    if (!response.ok)
    {
      return response;
    }

    nlohmann::json payload;
    try
    {
      payload = util::ParseJsonOrThrow(response.payload);
    }
    catch (...)
    {
      return ErrorResponse(500, "invalid plugin registry response");
    }

    std::string projection_err;
    if (!ApplyPluginRegistryPolicyProjection(
            &payload,
            params,
            capability_deps,
            &projection_err))
    {
      return ErrorResponse(
          500,
          projection_err.empty() ? "failed to project plugin registry policy" : projection_err);
    }

    return OkResponse(payload);
  }

} // namespace aw
