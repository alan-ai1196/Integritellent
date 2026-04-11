#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#include "app/capability_registry_query.h"
#include "app/event_stream_query.h"
#include "app/world_state_service.h"
#include "integrations/plugin_runtime.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/json_canon.h"

namespace
{
  std::string ReadStdin()
  {
    std::ostringstream buffer;
    buffer << std::cin.rdbuf();
    return buffer.str();
  }

  nlohmann::json ErrorJson(int error_code, const std::string &message)
  {
    return nlohmann::json{
        {"ok", false},
        {"error_code", error_code},
        {"error", message},
    };
  }

  nlohmann::json IpcResponseToJson(const std::string &operation, const aw::IpcResponse &response)
  {
    if (!response.ok)
    {
      return nlohmann::json{
          {"ok", false},
          {"operation", operation},
          {"error_code", response.error_code},
          {"error", response.error},
      };
    }

    return nlohmann::json{
        {"ok", true},
        {"operation", operation},
        {"payload", aw::util::ParseJsonStrict(response.payload)},
    };
  }

  aw::CapabilityHandlerDeps BuildCapabilityDeps()
  {
    aw::CapabilityHandlerDeps deps;
    deps.load_ui_settings = [](bool *normalized_changed)
    {
      if (normalized_changed)
      {
        *normalized_changed = false;
      }
      return nlohmann::json::object();
    };
    deps.write_ui_settings = [](const nlohmann::json &, std::string *)
    { return true; };
    deps.ensure_plugin_settings_values =
        [](nlohmann::json *, const aw::integrations::PluginManifest &, bool *changed)
    {
      if (changed)
      {
        *changed = false;
      }
      return nlohmann::json::object();
    };
    deps.normalize_render_backend = [](std::string value)
    { return value; };
    deps.is_valid_render_backend = [](const std::string &)
    { return true; };
    deps.build_storage_governance_json = [](const nlohmann::json &)
    { return nlohmann::json::object(); };
    deps.build_storage_usage_json = [](const std::filesystem::path &)
    { return nlohmann::json::object(); };
    deps.get_effective_render_backend_from_command_line = []()
    { return std::string("none"); };
    deps.dx12_runtime_present = []()
    { return false; };
    deps.get_recommended_render_backend = []()
    { return std::string("none"); };
    deps.now_unix_ms = []()
    { return int64_t{0}; };
    deps.get_store_worker = []()
    { return std::shared_ptr<aw::store::StoreWorker>(); };
    deps.build_world_state_response = [](aw::store::StoreApi &api, const std::string &workspace_id)
    {
      return aw::BuildWorldStateServiceResponse(api, workspace_id, {});
    };
    deps.apply_world_action = [](aw::store::StoreApi &api, const nlohmann::json &action)
    {
      return aw::ApplyWorldStateAction(api, action, {});
    };
    deps.append_world_audit = [](const std::string &, const std::string &, const nlohmann::json &)
    {};
    deps.append_agent_audit = [](const nlohmann::json &, const std::string &, const nlohmann::json &)
    {};
    deps.detach_deleted_pane = [](const std::string &)
    {};
    return deps;
  }

  aw::IpcResponse QueryWorldState(const nlohmann::json &request)
  {
    const auto db_path = request.contains("db_path") && request.at("db_path").is_string()
                             ? std::filesystem::path(request.at("db_path").get<std::string>())
                             : aw::store::GetDefaultWorkspaceDbPath();
    aw::store::StoreDb db(aw::store::StoreDbConfig{db_path});
    const auto open = db.Open();
    if (!open.ok)
    {
      return aw::ErrorResponse(500, open.error.empty() ? "failed to open workspace db" : open.error);
    }

    aw::store::StoreApi api(&db);
    const auto workspace_id = request.contains("workspace_id") && request.at("workspace_id").is_string()
                                  ? request.at("workspace_id").get<std::string>()
                                  : std::string();
    return aw::BuildWorldStateServiceResponse(api, workspace_id, {});
  }
} // namespace

int main()
{
  try
  {
    const auto raw_input = ReadStdin();
    if (raw_input.empty())
    {
      std::cout << aw::util::DumpCanonical(ErrorJson(400, "bridge host stdin is empty")) << std::endl;
      return 1;
    }

    const auto request = aw::util::ParseJsonStrict(raw_input);
    if (!request.is_object())
    {
      std::cout << aw::util::DumpCanonical(ErrorJson(400, "bridge host request must be a JSON object")) << std::endl;
      return 1;
    }

    const auto operation = request.value("operation", "");
    if (operation.empty())
    {
      std::cout << aw::util::DumpCanonical(ErrorJson(400, "operation is required")) << std::endl;
      return 1;
    }

    if (operation == "query-world-state")
    {
      std::cout << aw::util::DumpCanonical(IpcResponseToJson(operation, QueryWorldState(request))) << std::endl;
      return 0;
    }

    if (operation == "list-capabilities")
    {
      const auto params = request.contains("params") && request.at("params").is_object()
                              ? request.at("params")
                              : nlohmann::json::object();
      std::cout << aw::util::DumpCanonical(
                       IpcResponseToJson(
                           operation,
                           aw::BuildCapabilityRegistryListResponse(params, BuildCapabilityDeps())))
                << std::endl;
      return 0;
    }

    if (operation == "poll-event-stream")
    {
      const auto params = request.contains("params") && request.at("params").is_object()
                              ? request.at("params")
                              : nlohmann::json::object();
      aw::EventStreamQueryDeps deps;
      deps.load_ui_settings = []()
      { return nlohmann::json::object(); };
      std::cout << aw::util::DumpCanonical(
                       IpcResponseToJson(operation, aw::BuildEventStreamQueryResponse(params, deps)))
                << std::endl;
      return 0;
    }

    std::cout << aw::util::DumpCanonical(
                     ErrorJson(400, "unsupported operation: " + operation))
              << std::endl;
    return 1;
  }
  catch (const std::exception &error)
  {
    std::cout << aw::util::DumpCanonical(ErrorJson(500, error.what())) << std::endl;
    return 1;
  }
}
