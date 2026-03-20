#pragma once

#include <functional>
#include <filesystem>
#include <memory>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "integrations/plugin_runtime.h"
#include "nlohmann/json.hpp"

namespace aw
{
  namespace store
  {
    class StoreApi;
    class StoreWorker;
  }

  struct CapabilityHandlerDeps
  {
    std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<nlohmann::json(nlohmann::json *settings,
                                 const integrations::PluginManifest &manifest,
                                 bool *changed)>
        ensure_plugin_settings_values;
    std::function<std::optional<integrations::PluginManifest>(
        const std::vector<integrations::PluginManifest> &manifests,
        const std::string &plugin_id)>
        find_plugin_manifest;
    std::function<std::string(std::string)> normalize_render_backend;
    std::function<bool(const std::string &value)> is_valid_render_backend;
    std::function<nlohmann::json(const nlohmann::json &settings)> build_storage_governance_json;
    std::function<nlohmann::json(const std::filesystem::path &appdata_dir)> build_storage_usage_json;
    std::function<std::string()> get_effective_render_backend_from_command_line;
    std::function<bool()> dx12_runtime_present;
    std::function<std::string()> get_recommended_render_backend;
    std::function<int64_t()> now_unix_ms;
    std::function<std::shared_ptr<store::StoreWorker>()> get_store_worker;
    std::function<IpcResponse(store::StoreApi &api, const std::string &requested_workspace_id)>
        build_world_state_response;
    std::function<IpcResponse(store::StoreApi &api, const nlohmann::json &action)>
        apply_world_action;
    std::function<void(const std::string &kind,
                       const std::string &run_id,
                       const nlohmann::json &payload)>
        append_world_audit;
    std::function<void(const nlohmann::json &settings,
                       const std::string &kind,
                       const nlohmann::json &payload)>
        append_agent_audit;
    std::function<void(const std::string &pane_id)> detach_deleted_pane;
  };

  bool HandleCapabilityQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             IpcAsyncDeps async_deps,
                             const CapabilityHandlerDeps &deps);

} // namespace aw
