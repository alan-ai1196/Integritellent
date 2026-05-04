#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "app/capability_registry_query.h"
#include "app/event_stream_query.h"
#include "app/world_state_service.h"
#include "contracts/action_envelope.h"
#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "integrations/plugin_runtime.h"
#include "integrations/template_share.h"
#include "spdlog/spdlog.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"
#include "util/time_utils.h"

namespace
{
  std::string ReadStdin()
  {
    std::ostringstream buffer;
    buffer << std::cin.rdbuf();
    return buffer.str();
  }

  std::string NowIsoUtc()
  {
    const auto now = std::chrono::system_clock::now();
    const auto now_t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    aw::util::UtcTime(now_t, &tm);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
  }

  int64_t NowUnixMs()
  {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  }

  nlohmann::json ErrorJson(int error_code, const std::string &message)
  {
    return nlohmann::json{
        {"ok", false},
        {"error_code", error_code},
        {"error", message},
    };
  }

  std::optional<std::filesystem::path> OptionalAppDataDirFromParams(const nlohmann::json &params)
  {
    if (params.contains("appdata_dir") && params.at("appdata_dir").is_string())
    {
      return std::filesystem::path(params.at("appdata_dir").get<std::string>());
    }
    return std::nullopt;
  }

  aw::integrations::AgentAuditConfig BuildAuditConfig(
      const std::optional<std::filesystem::path> &appdata_dir)
  {
    aw::integrations::AgentAuditConfig config;
    if (appdata_dir)
    {
      config.log_path = aw::util::GetActionsLogPath(*appdata_dir);
      config.user_managed_path = true;
    }
    else
    {
      config.log_path = aw::util::GetActionsLogPath();
    }
    return config;
  }

  nlohmann::json BuildAuditSettings(const std::optional<std::filesystem::path> &appdata_dir)
  {
    nlohmann::json settings = nlohmann::json::object();
    aw::integrations::ApplyAgentAuditConfigToSettings(BuildAuditConfig(appdata_dir), &settings);
    return settings;
  }

  void AppendAuditEntry(const aw::integrations::AgentAuditConfig &config,
                        const std::string &channel,
                        const std::string &kind,
                        const std::string &run_id,
                        const nlohmann::json &payload)
  {
    nlohmann::json entry = nlohmann::json::object();
    entry["ts"] = NowIsoUtc();
    entry["level"] = "audit";
    entry["channel"] = channel;
    entry["kind"] = kind;
    entry["run_id"] = run_id;
    entry["origin"] = "";
    entry["url"] = "";
    entry["adapter_id"] = "";
    entry["state_id"] = "";
    entry["payload"] = payload;

    std::string ignored;
    if (!aw::integrations::AppendAuditEntry(config, entry, &ignored) && !ignored.empty())
    {
      spdlog::warn("swift-shell bridge audit append failed: {}", ignored);
    }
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

  nlohmann::json JsonPayloadResponse(const std::string &operation, nlohmann::json payload)
  {
    if (payload.is_object() && payload.value("ok", true) == false)
    {
      return nlohmann::json{
          {"ok", false},
          {"operation", operation},
          {"error_code", payload.value("error_code", 500)},
          {"error", payload.value("error", std::string("bridge host operation failed"))},
      };
    }

    return nlohmann::json{
        {"ok", true},
        {"operation", operation},
        {"payload", std::move(payload)},
    };
  }

  nlohmann::json BridgeSupportOperation(const std::string &id,
                                        const std::string &title,
                                        const std::string &category,
                                        const std::string &support,
                                        const std::string &detail)
  {
    return nlohmann::json{
        {"id", id},
        {"title", title},
        {"category", category},
        {"support", support},
        {"detail", detail},
    };
  }

  nlohmann::json DescribeBridgeSupport()
  {
    static constexpr const char *kTransportKind = "subprocess-flat-transport";
    static constexpr const char *kContractVersion = "swift-shell-bridge-host-1";
    static constexpr const char *kNotes =
        "Explicit bridge-host subprocess for shared query surfaces and the advertised world.action subset. "
        "Preview fallback remains shell-owned and non-authoritative for unsupported paths.";

    const std::vector<std::string> supported_world_action_types = {
        "node.create",
        "node.update",
        "node.delete",
        "edge.create",
        "edge.update",
        "edge.delete",
    };

    nlohmann::json operations = nlohmann::json::array({
        BridgeSupportOperation(
            "query-world-state",
            "Query workspace graph",
            "query",
            "bridge-backed",
            "Uses the shared world-state service against the workspace store."),
        BridgeSupportOperation(
            "ensure-bootstrap-workspace",
            "Ensure bootstrap workspace",
            "query",
            "bridge-backed",
            "Creates or returns the initial shared workspace in the workspace store."),
        BridgeSupportOperation(
            "list-capabilities",
            "List capabilities",
            "query",
            "bridge-backed",
            "Uses the shared capability registry query path."),
        BridgeSupportOperation(
            "poll-event-stream",
            "Poll event stream",
            "event",
            "bridge-backed",
            "Uses the shared event-stream query path backed by audit/event data."),
        BridgeSupportOperation(
            "list-template-registry",
            "List template registry",
            "template",
            "bridge-backed",
            "Uses the shared template-registry collection path."),
        BridgeSupportOperation(
            "export-template-safe",
            "Export template projection",
            "template",
            "bridge-backed",
            "Uses the shared template export path."),
        BridgeSupportOperation(
            "import-template-safe",
            "Import template projection",
            "template",
            "bridge-backed",
            "Uses the shared template import path."),
        BridgeSupportOperation(
            "world.action.apply",
            "Apply supported world action",
            "world-action",
            "bridge-backed-subset",
            "Routes only the advertised shared world.action subset through ApplyWorldStateAction."),
        BridgeSupportOperation(
            "shell.preview.fallback",
            "Shell preview fallback boundary",
            "boundary",
            "shell-owned",
            "Commands and mutations outside the advertised host-backed subset are not implemented here; any preview fallback stays explicit and non-authoritative in the shell."),
    });

    nlohmann::json world_action_support = nlohmann::json::object();
    world_action_support["mode"] = "shared-world-action-subset";
    world_action_support["supported_types"] = supported_world_action_types;
    world_action_support["unsupported_behavior"] =
        "Unlisted world.action types are not advertised as host-backed here. They must remain unsupported or explicit preview fallback in the shell.";

    nlohmann::json fallback_boundaries = nlohmann::json::array({
        nlohmann::json{
            {"id", "unsupported-world-action"},
            {"scope", "world.action.apply"},
            {"support", "not-advertised"},
            {"detail", "Only the listed node/edge lifecycle actions are currently advertised as host-backed."},
        },
        nlohmann::json{
            {"id", "non-world-command-dispatch"},
            {"scope", "command dispatch"},
            {"support", "shell-preview-fallback"},
            {"detail", "This host does not implement arbitrary shell command dispatch outside the query/template/world.action subset."},
        },
    });

    return nlohmann::json{
        {"ok", true},
        {"transport_kind", kTransportKind},
        {"contract_version", kContractVersion},
        {"notes", kNotes},
        {"operations", operations},
        {"world_action_support", world_action_support},
        {"fallback_boundaries", fallback_boundaries},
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
    { return NowUnixMs(); };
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

  aw::IpcResponse ApplyWorldAction(const nlohmann::json &request)
  {
    if (!request.contains("action") || !request.at("action").is_object())
    {
      return aw::ErrorResponse(400, "apply-world-action requires an action object");
    }

    const auto params = request.contains("params") && request.at("params").is_object()
                            ? request.at("params")
                            : nlohmann::json::object();
    const auto audit_config = BuildAuditConfig(OptionalAppDataDirFromParams(params));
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
    const auto action = request.at("action");
    auto response = aw::ApplyWorldStateAction(
        api,
        action,
        aw::WorldStateServiceDeps{
            .load_ui_settings = []()
            { return nlohmann::json::object(); },
            .now_unix_ms = []()
            { return NowUnixMs(); },
        });

    nlohmann::json response_payload = nlohmann::json::object();
    if (!response.payload.empty())
    {
      response_payload = aw::util::ParseJsonStrict(response.payload);
    }

    const auto correlation_id =
        aw::engine::contracts::ResolveActionCorrelationId(action, response_payload);
    const auto command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
        action,
        response_payload,
        response.ok,
        aw::engine::contracts::EnvelopeSource{"shell", "swift-shell-bridge-host"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        nlohmann::json{{"source_method", "world.action.apply"}},
        response.ok ? std::nullopt : std::optional<int>(response.error_code),
        response.ok ? std::nullopt : std::optional<std::string>(response.error),
        correlation_id);
    const auto event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
        action,
        response_payload,
        response.ok,
        aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        nlohmann::json{{"source_method", "world.action.apply"}},
        response.ok ? std::nullopt : std::optional<int>(response.error_code),
        response.ok ? std::nullopt : std::optional<std::string>(response.error),
        correlation_id,
        command_envelope.message_id);

    AppendAuditEntry(
        audit_config,
        "world",
        "world.action",
        "swift_shell_bridge_host",
        aw::engine::contracts::EnvelopeToJson(event_envelope));

    return aw::OkResponse(
        nlohmann::json{
            {"ok", response.ok},
            {"command_envelope", aw::engine::contracts::EnvelopeToJson(command_envelope)},
            {"event_envelope", aw::engine::contracts::EnvelopeToJson(event_envelope)},
        });
  }

  aw::IpcResponse EnsureBootstrapWorkspace(const nlohmann::json &request)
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
    std::vector<aw::store::WorkspaceRow> workspaces;
    std::string err;
    if (!api.ListWorkspaces(&workspaces, &err))
    {
      return aw::ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
    }

    std::string workspace_id;
    if (workspaces.empty())
    {
      aw::store::WorkspaceRow created;
      const auto name = request.contains("name") && request.at("name").is_string()
                            ? request.at("name").get<std::string>()
                            : std::string("Swift Shell Workspace");
      if (!api.CreateWorkspace(name, std::nullopt, std::nullopt, true, &created, &err))
      {
        return aw::ErrorResponse(500, err.empty() ? "CreateWorkspace failed" : err);
      }
      workspace_id = created.workspace_id;
    }
    else
    {
      workspace_id = workspaces.front().workspace_id;
    }

    return aw::BuildWorldStateServiceResponse(api, workspace_id, {});
  }

  nlohmann::json ListTemplateRegistry(const nlohmann::json &request)
  {
    const auto params = request.contains("params") && request.at("params").is_object()
                            ? request.at("params")
                            : nlohmann::json::object();

    auto find_repo_templates_from_cwd = []() -> std::filesystem::path
    {
      std::error_code ec;
      auto current = std::filesystem::current_path(ec);
      if (ec)
      {
        return {};
      }
      for (int depth = 0; depth < 8; ++depth)
      {
        const auto templates_path = current / "templates";
        if (std::filesystem::exists(current / "CMakeLists.txt", ec) &&
            std::filesystem::exists(templates_path, ec) && !ec)
        {
          return templates_path;
        }
        if (!current.has_parent_path())
        {
          break;
        }
        current = current.parent_path();
      }
      return {};
    };

    const auto templates_resolution = aw::util::GetTemplatesDirResolution();
    auto built_in_root = templates_resolution.path;
    if (params.contains("templates_dir") && params.at("templates_dir").is_string())
    {
      built_in_root = std::filesystem::path(params.at("templates_dir").get<std::string>());
    }

    const auto user_root = (params.contains("appdata_dir") && params.at("appdata_dir").is_string())
                               ? std::filesystem::path(params.at("appdata_dir").get<std::string>()) / "templates"
                               : std::filesystem::path(aw::util::GetAppDataRoot()) / "templates";
    std::error_code ec;
    if ((built_in_root.empty() || !std::filesystem::exists(built_in_root, ec) || ec) &&
        !aw::util::GetRepoRootDir().empty())
    {
      const auto repo_templates = aw::util::GetRepoRootDir() / "templates";
      ec.clear();
      if (std::filesystem::exists(repo_templates, ec) && !ec)
      {
        built_in_root = repo_templates;
      }
    }
    if ((built_in_root.empty() || !std::filesystem::exists(built_in_root, ec) || ec))
    {
      const auto cwd_templates = find_repo_templates_from_cwd();
      if (!cwd_templates.empty())
      {
        built_in_root = cwd_templates;
      }
    }

    std::vector<nlohmann::json> built_in =
        aw::integrations::CollectTemplateRegistryEntries(built_in_root, "built_in");
    std::vector<nlohmann::json> user;
    if (!std::filesystem::equivalent(built_in_root, user_root, ec))
    {
      user = aw::integrations::CollectTemplateRegistryEntries(user_root, "user");
    }

    return nlohmann::json{
        {"ok", true},
        {"built_in", built_in},
        {"user", user},
    };
  }

  nlohmann::json ExportTemplate(const nlohmann::json &request)
  {
    if (!request.contains("params") || !request.at("params").is_object())
    {
      return ErrorJson(400, "export-template-safe requires params object");
    }

    const auto &params = request.at("params");
    const auto workspace_id = params.value("workspace_id", "");
    if (workspace_id.empty())
    {
      return ErrorJson(400, "export-template-safe requires workspace_id");
    }

    aw::integrations::TemplateExportParams export_params;
    export_params.workspace_id = workspace_id;
    if (request.contains("db_path") && request.at("db_path").is_string())
    {
      export_params.workspace_db_path = std::filesystem::path(request.at("db_path").get<std::string>());
    }
    if (params.contains("appdata_dir") && params.at("appdata_dir").is_string())
    {
      export_params.appdata_dir = std::filesystem::path(params.at("appdata_dir").get<std::string>());
    }
    export_params.target_user_template_library =
        params.value("target_user_template_library", false);
    export_params.name = params.value("name", "Swift Shell Export");
    export_params.description = params.value("description", "Exported from Swift Shell");
    if (params.contains("out_dir") && params.at("out_dir").is_string())
    {
      export_params.out_dir = std::filesystem::path(params.at("out_dir").get<std::string>());
    }
    if (params.contains("source_asset_ref") && params.at("source_asset_ref").is_string())
    {
      export_params.source_asset_ref = params.at("source_asset_ref").get<std::string>();
    }
    if (params.contains("source_revision_ref") && params.at("source_revision_ref").is_string())
    {
      export_params.source_revision_ref = params.at("source_revision_ref").get<std::string>();
    }
    if (params.contains("source_workspace_ref") && params.at("source_workspace_ref").is_string())
    {
      export_params.source_workspace_ref = params.at("source_workspace_ref").get<std::string>();
    }
    if (params.contains("template_promotion_state") && params.at("template_promotion_state").is_string())
    {
      aw::engine::contracts::TemplatePromotionState promotion_state;
      if (!aw::engine::contracts::TryParseTemplatePromotionState(
              params.at("template_promotion_state").get<std::string>(),
              &promotion_state))
      {
        return ErrorJson(400, "export-template-safe invalid template_promotion_state");
      }
      export_params.template_promotion_state = promotion_state;
    }

    const auto result = aw::integrations::ExportTemplateSafe(export_params);
    if (!result.ok)
    {
      return ErrorJson(500, result.error.empty() ? "template export failed" : result.error);
    }

    return nlohmann::json{
        {"ok", true},
        {"output_dir", result.output_dir.string()},
        {"zip_path", result.zip_path.string()},
        {"readme_path", result.readme_path.string()},
        {"share_card_path", result.share_card_path.string()},
        {"template_kind", result.template_kind},
        {"template_promotion_state", result.template_promotion_state ? nlohmann::json(*result.template_promotion_state) : nlohmann::json(nullptr)},
        {"source_workspace_ref", result.source_workspace_ref ? nlohmann::json(*result.source_workspace_ref) : nlohmann::json(nullptr)},
        {"source_asset_ref", result.source_asset_ref ? nlohmann::json(*result.source_asset_ref) : nlohmann::json(nullptr)},
        {"source_revision_ref", result.source_revision_ref ? nlohmann::json(*result.source_revision_ref) : nlohmann::json(nullptr)},
        {"narrative_refs", result.narrative_refs},
    };
  }

  nlohmann::json ImportTemplate(const nlohmann::json &request)
  {
    if (!request.contains("params") || !request.at("params").is_object())
    {
      return ErrorJson(400, "import-template-safe requires params object");
    }

    const auto &params = request.at("params");
    const auto zip_path = params.value("zip_path", "");
    if (zip_path.empty())
    {
      return ErrorJson(400, "import-template-safe requires zip_path");
    }

    aw::integrations::TemplateImportParams import_params;
    import_params.zip_path = std::filesystem::path(zip_path);
    if (request.contains("db_path") && request.at("db_path").is_string())
    {
      import_params.workspace_db_path = std::filesystem::path(request.at("db_path").get<std::string>());
    }
    if (params.contains("appdata_dir") && params.at("appdata_dir").is_string())
    {
      import_params.appdata_dir = std::filesystem::path(params.at("appdata_dir").get<std::string>());
    }
    else if (import_params.workspace_db_path)
    {
      const auto workspace_dir = import_params.workspace_db_path->parent_path();
      if (!workspace_dir.empty() && workspace_dir.filename() == "workspace")
      {
        import_params.appdata_dir = workspace_dir.parent_path();
      }
      else
      {
        import_params.appdata_dir = workspace_dir;
      }
    }
    else
    {
      import_params.appdata_dir = aw::util::GetAppDataDir();
    }
    if (params.contains("selected_content_types") && params.at("selected_content_types").is_array())
    {
      for (const auto &entry : params.at("selected_content_types"))
      {
        if (entry.is_string())
        {
          import_params.selected_content_types.push_back(entry.get<std::string>());
        }
      }
    }

    const auto result = aw::integrations::ImportTemplateSafe(import_params);
    if (!result.ok)
    {
      return ErrorJson(500, result.error.empty() ? "template import failed" : result.error);
    }

    return nlohmann::json{
        {"ok", true},
        {"workspace_id", result.workspace_id},
        {"workspace_root", result.workspace_root.string()},
        {"imported_content_types", result.imported_content_types},
        {"source_workspace_ref", result.source_workspace_ref ? nlohmann::json(*result.source_workspace_ref) : nlohmann::json(nullptr)},
        {"source_asset_ref", result.source_asset_ref ? nlohmann::json(*result.source_asset_ref) : nlohmann::json(nullptr)},
        {"source_revision_ref", result.source_revision_ref ? nlohmann::json(*result.source_revision_ref) : nlohmann::json(nullptr)},
        {"template_promotion_state", result.template_promotion_state ? nlohmann::json(*result.template_promotion_state) : nlohmann::json(nullptr)},
        {"narrative_refs", result.narrative_refs},
        {"readme_ref", result.readme_ref ? nlohmann::json(*result.readme_ref) : nlohmann::json(nullptr)},
        {"share_card_ref", result.share_card_ref ? nlohmann::json(*result.share_card_ref) : nlohmann::json(nullptr)},
        {"readme_path", result.readme_path ? nlohmann::json(*result.readme_path) : nlohmann::json(nullptr)},
        {"share_card_path", result.share_card_path ? nlohmann::json(*result.share_card_path) : nlohmann::json(nullptr)},
    };
  }
} // namespace

int main()
{
  try
  {
    spdlog::set_level(spdlog::level::off);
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

    if (operation == "apply-world-action")
    {
      std::cout << aw::util::DumpCanonical(
                       IpcResponseToJson(operation, ApplyWorldAction(request)))
                << std::endl;
      return 0;
    }

    if (operation == "ensure-bootstrap-workspace")
    {
      std::cout << aw::util::DumpCanonical(
                       IpcResponseToJson(operation, EnsureBootstrapWorkspace(request)))
                << std::endl;
      return 0;
    }

    if (operation == "poll-event-stream")
    {
      const auto params = request.contains("params") && request.at("params").is_object()
                              ? request.at("params")
                              : nlohmann::json::object();
      aw::EventStreamQueryDeps deps;
      const auto settings = BuildAuditSettings(OptionalAppDataDirFromParams(params));
      deps.load_ui_settings = [settings]()
      { return settings; };
      std::cout << aw::util::DumpCanonical(
                       IpcResponseToJson(operation, aw::BuildEventStreamQueryResponse(params, deps)))
                << std::endl;
      return 0;
    }

    if (operation == "list-template-registry")
    {
      std::cout << aw::util::DumpCanonical(
                       nlohmann::json{
                           {"ok", true},
                           {"operation", operation},
                           {"payload", ListTemplateRegistry(request)},
                       })
                << std::endl;
      return 0;
    }

    if (operation == "describe-bridge-support")
    {
      std::cout << aw::util::DumpCanonical(
                       nlohmann::json{
                           {"ok", true},
                           {"operation", operation},
                           {"payload", DescribeBridgeSupport()},
                       })
                << std::endl;
      return 0;
    }

    if (operation == "export-template-safe")
    {
      std::cout << aw::util::DumpCanonical(
                       JsonPayloadResponse(operation, ExportTemplate(request)))
                << std::endl;
      return 0;
    }

    if (operation == "import-template-safe")
    {
      std::cout << aw::util::DumpCanonical(
                       JsonPayloadResponse(operation, ImportTemplate(request)))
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
