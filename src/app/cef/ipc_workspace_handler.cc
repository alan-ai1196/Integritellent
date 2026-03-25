#include "app/cef/ipc_workspace_handler.h"

#include <algorithm>
#include <thread>
#include <unordered_map>
#include <vector>

#include "app/win/main_window.h"
#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "integrations/log_indexer.h"
#include "integrations/log_indexer_service.h"
#include "integrations/workspace_snapshot.h"
#include "store/store_worker.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

    IpcResponse BuildWorkspaceQueryEnvelopeResponse(const std::string &query_name,
                                                    nlohmann::json payload,
                                                    nlohmann::json context,
                                                    nlohmann::json target,
                                                    std::optional<std::string> correlation_id,
                                                    std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", query_name},
          {"query_plane", "workspace-domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "query",
          query_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "qry");
      const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "workspace"},
          {"kind", "workspace.query"},
          {"run_id", "workspace_query_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return OkResponse(envelope_json);
    }

    IpcResponse BuildWorkspaceCommandEnvelopeResponse(const std::string &command_name,
                                                      nlohmann::json payload,
                                                      nlohmann::json context,
                                                      nlohmann::json target,
                                                      std::optional<std::string> correlation_id,
                                                      std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", command_name},
          {"command_plane", "domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          command_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "cmd");
      const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "workspace"},
          {"kind", "workspace.command"},
          {"run_id", "workspace_command_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return OkResponse(envelope_json);
    }

    std::optional<std::string> LegacyBlockTypeFromNodeKind(const std::string &node_kind)
    {
      if (node_kind == "page")
      {
        return std::string("page");
      }
      if (node_kind == "system")
      {
        return std::string("system");
      }
      if (node_kind == "code")
      {
        return std::string("code");
      }
      if (node_kind == "paragraph")
      {
        return std::string("paragraph");
      }
      if (node_kind == "run_detail_view")
      {
        return std::string("run-detail");
      }
      return std::nullopt;
    }

    std::string NodeKindFromLegacyBlockType(const std::string &block_type)
    {
      if (block_type == "run-detail")
      {
        return "run_detail_view";
      }
      return block_type;
    }

  } // namespace

  bool HandleWorkspaceQuery(const std::string &method,
                            const nlohmann::json &params,
                            CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                            IpcAsyncDeps async_deps,
                            const WorkspaceHandlerDeps &deps)
  {
    auto *main_window = deps.main_window;
    auto worker = main_window ? main_window->store_worker() : nullptr;
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");

    if (method == "workspace.list")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      auto future = worker->Post([deps, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::vector<aw::store::WorkspaceRow> rows;
        std::string err;
        if (!api.ListWorkspaces(&rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : rows) {
          resp["rows"].push_back(deps.workspace_row_to_json(row));
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.list",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "workspace_registry"}, {"entity_id", "workspace"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.get")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.get: missing workspace_id");
        return true;
      }
      auto future = worker->Post([deps, workspace_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto row = api.GetWorkspace(workspace_id, &err);
        if (!row) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "workspace not found" : err);
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.get",
            nlohmann::json{{"ok", true}, {"workspace", deps.workspace_row_to_json(*row)}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.create")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto name = params.value("name", "Workspace");
      const auto layout_version_raw = params.value("layout_version", "");
      const bool set_default = params.value("set_default", false);
      std::optional<std::string> ui_prefs_json;
      if (params.contains("ui_prefs"))
      {
        const auto &prefs = params.at("ui_prefs");
        if (prefs.is_null())
        {
          ui_prefs_json = std::nullopt;
        }
        else if (!prefs.is_object())
        {
          callback->Failure(400, "workspace.create: ui_prefs must be an object");
          return true;
        }
        else
        {
          try
          {
            ui_prefs_json = aw::util::DumpCanonical(prefs);
          }
          catch (const std::exception &e)
          {
            callback->Failure(400, e.what());
            return true;
          }
        }
      }
      const std::optional<std::string> layout_version =
          layout_version_raw.empty() ? std::nullopt : std::optional<std::string>(layout_version_raw);
      auto future = worker->Post([deps, name, layout_version, ui_prefs_json, set_default, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        aw::store::WorkspaceRow row;
        std::string err;
        if (!api.CreateWorkspace(name, layout_version, ui_prefs_json, set_default, &row, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.create",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", err.empty() ? "CreateWorkspace failed" : err},
              },
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "workspace.create",
            nlohmann::json{{"ok", true}, {"workspace", deps.workspace_row_to_json(row)}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", row.workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.update")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.update: missing workspace_id");
        return true;
      }

      std::optional<std::string> name;
      std::optional<std::string> layout_version;
      std::optional<std::string> ui_prefs_json;

      if (params.contains("name"))
      {
        if (!params.at("name").is_string())
        {
          callback->Failure(400, "workspace.update: name must be a string");
          return true;
        }
        name = params.at("name").get<std::string>();
      }
      if (params.contains("layout_version"))
      {
        const auto &lv = params.at("layout_version");
        if (lv.is_null())
        {
          layout_version = std::nullopt;
        }
        else if (!lv.is_string())
        {
          callback->Failure(400, "workspace.update: layout_version must be a string");
          return true;
        }
        else
        {
          layout_version = lv.get<std::string>();
        }
      }
      if (params.contains("ui_prefs"))
      {
        const auto &prefs = params.at("ui_prefs");
        if (prefs.is_null())
        {
          ui_prefs_json = std::nullopt;
        }
        else if (!prefs.is_object())
        {
          callback->Failure(400, "workspace.update: ui_prefs must be an object");
          return true;
        }
        else
        {
          try
          {
            ui_prefs_json = aw::util::DumpCanonical(prefs);
          }
          catch (const std::exception &e)
          {
            callback->Failure(400, e.what());
            return true;
          }
        }
      }

      const auto now = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      auto future = worker->Post([deps, workspace_id, name, layout_version, ui_prefs_json, now, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        auto row = api.GetWorkspace(workspace_id, &err);
        if (!row) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.update",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", err.empty() ? 404 : 500},
                  {"error", err.empty() ? "workspace not found" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        if (name) row->name = *name;
        if (layout_version.has_value()) row->layout_version = layout_version;
        if (ui_prefs_json.has_value()) row->ui_prefs_json = ui_prefs_json;
        row->updated_at_ms = now;
        if (!api.UpsertWorkspaceRow(*row, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.update",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", err.empty() ? "UpsertWorkspace failed" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "workspace.update",
            nlohmann::json{{"ok", true}, {"workspace", deps.workspace_row_to_json(*row)}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.delete")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.delete: missing workspace_id");
        return true;
      }
      auto future = worker->Post([deps, workspace_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.DeleteWorkspace(workspace_id, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.delete",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", err.empty() ? "DeleteWorkspace failed" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        if (settings.value("last_workspace_id", "") == workspace_id) {
          settings.erase("last_workspace_id");
          std::string write_err;
          if (deps.write_ui_settings && !deps.write_ui_settings(settings, &write_err)) {
            return BuildWorkspaceCommandEnvelopeResponse(
                "workspace.delete",
                nlohmann::json{
                    {"ok", false},
                    {"error_code", 500},
                    {"error", write_err.empty() ? "failed to update ui settings" : write_err},
                },
                nlohmann::json{{"workspace_id", workspace_id}},
                nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                correlation_id,
                trace_id);
          }
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "workspace.delete",
            nlohmann::json{{"ok", true}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.setDefault")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.setDefault: missing workspace_id");
        return true;
      }
      auto future = worker->Post([workspace_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.SetDefaultWorkspace(workspace_id, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.setDefault",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", err.empty() ? "SetDefaultWorkspace failed" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "workspace.setDefault",
            nlohmann::json{{"ok", true}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.switch")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.switch: missing workspace_id");
        return true;
      }
      const auto now = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      auto future = worker->Post([deps, workspace_id, now, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.UpdateWorkspaceLastOpened(workspace_id, now, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.switch",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", err.empty() ? "UpdateWorkspaceLastOpened failed" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
        settings["last_workspace_id"] = workspace_id;
        std::string write_err;
        if (deps.write_ui_settings && !deps.write_ui_settings(settings, &write_err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.switch",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", 500},
                  {"error", write_err.empty() ? "failed to update ui settings" : write_err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "workspace.switch",
            nlohmann::json{{"ok", true}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.copy")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "workspace.copy: missing workspace_id");
        return true;
      }
      const auto name_override = params.value("name", "");
      const auto now = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      auto future = worker->Post([deps, workspace_id, name_override, now, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto src_workspace = api.GetWorkspace(workspace_id, &err);
        if (!src_workspace) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.copy",
              nlohmann::json{
                  {"ok", false},
                  {"error_code", err.empty() ? 404 : 500},
                  {"error", err.empty() ? "workspace not found" : err},
              },
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        std::vector<aw::store::DesktopNodeRow> src_nodes;
        if (!api.ListDesktopNodes(workspace_id, &src_nodes, &err)) {
          return ErrorResponse(500, err.empty() ? "ListDesktopNodes failed" : err);
        }
        std::vector<aw::store::DesktopEdgeRow> src_edges;
        if (!api.ListDesktopEdges(workspace_id, &src_edges, &err)) {
          return ErrorResponse(500, err.empty() ? "ListDesktopEdges failed" : err);
        }

        const std::string new_name = name_override.empty() ? (src_workspace->name + " Copy") : name_override;
        aw::store::WorkspaceRow new_workspace;
        if (!api.CreateWorkspace(new_name, src_workspace->layout_version, src_workspace->ui_prefs_json, false, &new_workspace, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateWorkspace failed" : err);
        }

        std::unordered_map<std::string, std::string> node_id_map;
        std::vector<bool> copied(src_nodes.size(), false);
        size_t copied_count = 0;
        while (copied_count < src_nodes.size()) {
          bool made_progress = false;
          for (size_t i = 0; i < src_nodes.size(); ++i) {
            if (copied[i]) {
              continue;
            }
            const auto &src_node = src_nodes[i];
            std::optional<std::string> mapped_parent = std::nullopt;
            if (src_node.parent_node_id && !src_node.parent_node_id->empty()) {
              const auto it = node_id_map.find(*src_node.parent_node_id);
              if (it == node_id_map.end()) {
                continue;
              }
              mapped_parent = it->second;
            }
            aw::store::DesktopNodeRow copied_node;
            if (!api.CreateDesktopNode(
                    new_workspace.workspace_id,
                    src_node.node_type,
                    src_node.state,
                    src_node.title,
                    src_node.url,
                    src_node.note,
                    src_node.color,
                    src_node.quick_resume_enabled,
                    src_node.resume_state,
                    src_node.last_scroll_json,
                    src_node.offline_artifacts_json,
                    mapped_parent,
                    src_node.x,
                    src_node.y,
                    src_node.w,
                    src_node.h,
                    std::optional<int64_t>(src_node.z_index),
                    src_node.is_focused,
                    src_node.source_tab_id,
                    &copied_node,
                    &err)) {
              return ErrorResponse(500, err.empty() ? "CreateDesktopNode copy failed" : err);
            }
            node_id_map.emplace(src_node.node_id, copied_node.node_id);
            copied[i] = true;
            copied_count += 1;
            made_progress = true;
          }
          if (!made_progress) {
            return BuildWorkspaceCommandEnvelopeResponse(
                "workspace.copy",
                nlohmann::json{
                    {"ok", false},
                    {"error_code", 500},
                    {"error", "workspace.copy: failed to resolve parent node order"},
                },
                nlohmann::json{{"workspace_id", workspace_id}},
                nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                correlation_id,
                trace_id);
          }
        }

        for (const auto &src_edge : src_edges) {
          const auto from_it = node_id_map.find(src_edge.from_node_id);
          const auto to_it = node_id_map.find(src_edge.to_node_id);
          if (from_it == node_id_map.end() || to_it == node_id_map.end()) {
              return BuildWorkspaceCommandEnvelopeResponse(
                  "workspace.copy",
                  nlohmann::json{
                      {"ok", false},
                      {"error_code", 500},
                      {"error", "workspace.copy: edge node mapping missing"},
                  },
                  nlohmann::json{{"workspace_id", workspace_id}},
                  nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                  correlation_id,
                  trace_id);
            }
          aw::store::DesktopEdgeRow copied_edge;
          if (!api.CreateDesktopEdge(
                  new_workspace.workspace_id,
                  from_it->second,
                  to_it->second,
                  src_edge.relation_type,
                  src_edge.label,
                  src_edge.source_url,
                  src_edge.source_anchor_text,
                  src_edge.weakened,
                  src_edge.broken,
                  &copied_edge,
                  &err)) {
            return ErrorResponse(500, err.empty() ? "CreateDesktopEdge copy failed" : err);
          }
        }

        for (const auto &src_node : src_nodes) {
          if (src_node.node_type != "folder") {
            continue;
          }
          const auto mapped_folder = node_id_map.find(src_node.node_id);
          if (mapped_folder == node_id_map.end()) {
              return BuildWorkspaceCommandEnvelopeResponse(
                  "workspace.copy",
                  nlohmann::json{
                      {"ok", false},
                      {"error_code", 500},
                      {"error", "workspace.copy: folder mapping missing"},
                  },
                  nlohmann::json{{"workspace_id", workspace_id}},
                  nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                  correlation_id,
                  trace_id);
            }
          std::vector<aw::store::FolderItemRow> src_items;
          if (!api.ListFolderItems(src_node.node_id, &src_items, &err)) {
            return ErrorResponse(500, err.empty() ? "ListFolderItems failed" : err);
          }
          for (const auto &src_item : src_items) {
            aw::store::FolderItemRow copied_item = src_item;
            copied_item.folder_id = mapped_folder->second;
            if (!api.UpsertFolderItemRow(copied_item, &err)) {
              return ErrorResponse(500, err.empty() ? "UpsertFolderItemRow copy failed" : err);
            }
          }
        }

        new_workspace.updated_at_ms = now;
        if (!api.UpsertWorkspaceRow(new_workspace, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertWorkspace failed" : err);
        }

          return BuildWorkspaceCommandEnvelopeResponse(
              "workspace.copy",
              nlohmann::json{{"ok", true}, {"workspace", deps.workspace_row_to_json(new_workspace)}},
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", new_workspace.workspace_id}},
              correlation_id,
              trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.tabs.list")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "tab.list: missing workspace_id");
        return true;
      }
      auto future = worker->Post([deps, workspace_id](aw::store::StoreApi &api)
                                 {
        std::vector<aw::store::DesktopNodeRow> nodes;
        std::string err;
        if (!api.ListDesktopNodes(workspace_id, &nodes, &err)) {
          return ErrorResponse(500, err.empty() ? "ListDesktopNodes failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        std::unordered_set<std::string> seen;
        for (const auto &node : nodes) {
          if (node.node_type != "pane") {
            continue;
          }
          const auto tab_id = node.source_tab_id.value_or(node.node_id);
          if (!seen.insert(tab_id).second) {
            continue;
          }
          resp["rows"].push_back(nlohmann::json{
              {"tab_id", tab_id},
              {"workspace_id", node.workspace_id},
              {"title_last", node.title ? nlohmann::json(*node.title) : nlohmann::json("")},
              {"url_last", node.url ? nlohmann::json(*node.url) : nlohmann::json("")},
              {"color", node.color ? nlohmann::json(*node.color) : nlohmann::json("")},
              {"resume_state", node.resume_state ? nlohmann::json(*node.resume_state) : nlohmann::json("")},
              {"last_scroll", node.last_scroll_json ? aw::util::ParseJsonStrict(*node.last_scroll_json)
                                                     : nlohmann::json(nullptr)},
              {"offline_artifacts", node.offline_artifacts_json ? aw::util::ParseJsonStrict(*node.offline_artifacts_json)
                                                                 : nlohmann::json(nullptr)},
              {"position", node.z_index},
          });
        }
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.tabs.reorder")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "tab.reorder: missing workspace_id");
        return true;
      }
      std::vector<std::string> ordered_ids;
      if (params.contains("tab_ids") && params.at("tab_ids").is_array())
      {
        for (const auto &entry : params.at("tab_ids"))
        {
          if (entry.is_string())
          {
            ordered_ids.push_back(entry.get<std::string>());
          }
        }
      }
      auto future = worker->Post([workspace_id, ordered_ids, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        std::vector<aw::store::DesktopNodeRow> nodes;
        if (!api.ListDesktopNodes(workspace_id, &nodes, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.reorder",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "ListDesktopNodes failed" : err}},
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        std::unordered_set<std::string> seen_tabs;
        std::vector<std::string> normalized_tabs;
        for (const auto& tab_id : ordered_ids) {
          if (!tab_id.empty() && seen_tabs.insert(tab_id).second) {
            normalized_tabs.push_back(tab_id);
          }
        }
        for (const auto& node : nodes) {
          if (node.node_type != "pane") {
            continue;
          }
          const auto tab_id = node.source_tab_id.value_or(node.node_id);
          if (seen_tabs.insert(tab_id).second) {
            normalized_tabs.push_back(tab_id);
          }
        }

        std::vector<std::string> ordered_node_ids;
        for (const auto& tab_id : normalized_tabs) {
          for (const auto& node : nodes) {
            if (node.node_type != "pane") {
              continue;
            }
            const auto node_tab_id = node.source_tab_id.value_or(node.node_id);
            if (node_tab_id == tab_id) {
              ordered_node_ids.push_back(node.node_id);
            }
          }
        }
        if (!api.ReorderDesktopNodes(workspace_id, ordered_node_ids, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.reorder",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "ReorderDesktopNodes failed" : err}},
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "shell.tabs.reorder",
            nlohmann::json{{"ok", true}},
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.tabs.setActive")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      const auto tab_id = params.value("tab_id", "");
      if (workspace_id.empty() || tab_id.empty())
      {
        callback->Failure(400, "tab.setActive: missing workspace_id or tab_id");
        return true;
      }
      const auto now = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      auto future = worker->Post([workspace_id, tab_id, now, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        std::vector<aw::store::DesktopNodeRow> nodes;
        if (!api.ListDesktopNodes(workspace_id, &nodes, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.setActive",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "ListDesktopNodes failed" : err}},
              nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        const auto found = std::any_of(nodes.begin(), nodes.end(),
                                       [&](const aw::store::DesktopNodeRow& node) {
                                         return node.node_type == "pane" &&
                                                node.source_tab_id.value_or(node.node_id) == tab_id;
                                       });
        if (!found) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.setActive",
              nlohmann::json{{"ok", false}, {"error_code", 404}, {"error", "tab not found"}},
              nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        auto workspace = api.GetWorkspace(workspace_id, &err);
        if (!workspace) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.setActive",
              nlohmann::json{{"ok", false}, {"error_code", err.empty() ? 404 : 500}, {"error", err.empty() ? "workspace not found" : err}},
              nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        nlohmann::json prefs = nlohmann::json::object();
        if (workspace->ui_prefs_json && !workspace->ui_prefs_json->empty()) {
          try {
            prefs = util::ParseJsonStrict(*workspace->ui_prefs_json);
          } catch (const std::exception &e) {
            return BuildWorkspaceCommandEnvelopeResponse(
                "shell.tabs.setActive",
                nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", std::string("invalid workspace ui_prefs: ") + e.what()}},
                nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
                nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                correlation_id,
                trace_id);
          }
          if (!prefs.is_object()) {
            prefs = nlohmann::json::object();
          }
        }
        prefs["active_tab_id"] = tab_id;
        try {
          workspace->ui_prefs_json = util::DumpCanonical(prefs);
        } catch (const std::exception &e) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.setActive",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", e.what()}},
              nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        workspace->updated_at_ms = now;
        if (!api.UpsertWorkspaceRow(*workspace, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.tabs.setActive",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "UpsertWorkspace failed" : err}},
              nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "shell.tabs.setActive",
            nlohmann::json{{"ok", true}, {"workspace_id", workspace_id}, {"tab_id", tab_id}},
            nlohmann::json{{"workspace_id", workspace_id}, {"tab_id", tab_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.panes.reorderZ")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "pane.reorderZ: missing workspace_id");
        return true;
      }
      std::vector<std::string> ordered_ids;
      if (params.contains("pane_ids") && params.at("pane_ids").is_array())
      {
        for (const auto &entry : params.at("pane_ids"))
        {
          if (entry.is_string())
          {
            ordered_ids.push_back(entry.get<std::string>());
          }
        }
      }
      auto future = worker->Post([workspace_id, ordered_ids](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.ReorderDesktopNodes(workspace_id, ordered_ids, &err)) {
          return ErrorResponse(500, err.empty() ? "ReorderDesktopNodes failed" : err);
        }
        return OkResponse(nlohmann::json{{"ok", true}}); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "shell.panes.focus")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto workspace_id = params.value("workspace_id", "");
      const auto pane_id = params.value("pane_id", "");
      if (workspace_id.empty() || pane_id.empty())
      {
        callback->Failure(400, "pane.focus: missing workspace_id or pane_id");
        return true;
      }
      if (main_window && main_window->live_manager())
      {
        main_window->live_manager()->FocusPane(pane_id);
      }
      auto future = worker->Post([workspace_id, pane_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.FocusDesktopNode(workspace_id, pane_id, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "shell.panes.focus",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "FocusDesktopNode failed" : err}},
              nlohmann::json{{"workspace_id", workspace_id}, {"pane_id", pane_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "shell.panes.focus",
            nlohmann::json{{"ok", true}},
            nlohmann::json{{"workspace_id", workspace_id}, {"pane_id", pane_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getLayoutState")
    {
      nlohmann::json resp;
      resp["ok"] = true;
      resp["layout"] = deps.build_workspace_layout_state ? deps.build_workspace_layout_state()
                                                         : nlohmann::json::object();
      callback->Success(resp.dump());
      return true;
    }

    if (method == "workspace.listSchemas")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      auto future = worker->Post([deps, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::vector<aw::store::SchemaRow> rows;
        std::string err;
        if (!api.ListSchemas(&rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListSchemas failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : rows) {
          resp["rows"].push_back(deps.schema_row_to_json(row));
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.listSchemas",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "schema_registry"}, {"entity_id", "workspace"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getSchema")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto schema_id = params.value("schema_id", "");
      if (schema_id.empty())
      {
        callback->Failure(400, "workspace.getSchema: missing schema_id");
        return true;
      }
      auto future = worker->Post([deps, schema_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto row = api.GetSchema(schema_id, &err);
        if (!row) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "schema not found" : err);
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.getSchema",
            nlohmann::json{{"ok", true}, {"schema", deps.schema_row_to_json(*row)}},
            nlohmann::json{{"schema_id", schema_id}},
            nlohmann::json{{"entity_type", "schema"}, {"entity_id", schema_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.listViews")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto schema_id = params.value("schema_id", "");
      if (schema_id.empty())
      {
        callback->Failure(400, "workspace.listViews: missing schema_id");
        return true;
      }
      auto future = worker->Post([deps, schema_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::vector<aw::store::ViewRow> rows;
        std::string err;
        if (!api.ListViews(schema_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListViews failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : rows) {
          resp["rows"].push_back(deps.view_row_to_json(row));
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.listViews",
            std::move(resp),
            nlohmann::json{{"schema_id", schema_id}},
            nlohmann::json{{"entity_type", "schema"}, {"entity_id", schema_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getView")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto view_id = params.value("view_id", "");
      if (view_id.empty())
      {
        callback->Failure(400, "workspace.getView: missing view_id");
        return true;
      }
      auto future = worker->Post([deps, view_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto row = api.GetView(view_id, &err);
        if (!row) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "view not found" : err);
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.getView",
            nlohmann::json{{"ok", true}, {"view", deps.view_row_to_json(*row)}},
            nlohmann::json{{"view_id", view_id}},
            nlohmann::json{{"entity_type", "view"}, {"entity_id", view_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.queryView")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto view_id = params.value("view_id", "");
      if (view_id.empty())
      {
        callback->Failure(400, "workspace.queryView: missing view_id");
        return true;
      }
      aw::store::ViewQueryParams query;
      int limit = params.value("limit", 0);
      if (limit < 0) limit = 0;
      if (limit > 200) limit = 200;
      query.limit = limit;
      if (params.contains("cursor") && !params.at("cursor").is_null())
      {
        std::string cursor_err;
        const auto cursor = deps.parse_view_cursor(params.at("cursor"), &cursor_err);
        if (!cursor)
        {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
        query.cursor = *cursor;
      }
      const auto workspace_id = params.value("workspace_id", "");
      if (!workspace_id.empty()) query.workspace_id = workspace_id;
      auto future = worker->Post([deps, view_id, query, workspace_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        aw::store::ViewQueryResult result;
        std::string err;
        if (!api.QueryView(view_id, query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryView failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["schema_id"] = result.schema_id;
        resp["columns"] = result.columns;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : result.rows) {
          nlohmann::json values = nlohmann::json::object();
          for (size_t i = 0; i < result.columns.size(); ++i) {
            const auto &key = result.columns[i];
            if (i >= row.values_json.size() || !row.values_json[i]) {
              values[key] = nullptr;
              continue;
            }
            try {
              values[key] = aw::util::ParseJsonStrict(*row.values_json[i]);
            } catch (...) {
              values[key] = nullptr;
            }
          }
          nlohmann::json row_json;
          row_json["block_id"] = row.block_id;
          row_json["updated_at"] = row.updated_at_ms;
          row_json["values"] = std::move(values);
          resp["rows"].push_back(std::move(row_json));
        }
        resp["next_cursor"] = result.next_cursor ? deps.view_cursor_to_json(*result.next_cursor)
                                                 : nlohmann::json(nullptr);
        nlohmann::json context = nlohmann::json{{"view_id", view_id}, {"schema_id", result.schema_id}};
        if (!workspace_id.empty()) {
          context["workspace_id"] = workspace_id;
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.queryView",
            std::move(resp),
            std::move(context),
            nlohmann::json{{"entity_type", "view"}, {"entity_id", view_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.listChildren")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_id = params.value("parent_id", "");
      if (parent_id.empty())
      {
        callback->Failure(400, "workspace.listChildren: missing parent_id");
        return true;
      }
      auto future = worker->Post([deps, parent_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::vector<aw::store::BlockWithProperties> rows;
        std::string err;
        if (!api.ListChildrenOrdered(parent_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListChildrenOrdered failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : rows) {
          resp["rows"].push_back(deps.block_with_props_to_json(row));
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.listChildren",
            std::move(resp),
            nlohmann::json{{"parent_id", parent_id}},
            nlohmann::json{{"entity_type", "block"}, {"entity_id", parent_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getBlock")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto block_id = params.value("block_id", "");
      if (block_id.empty())
      {
        callback->Failure(400, "workspace.getBlock: missing block_id");
        return true;
      }
      auto future = worker->Post([deps, block_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto row = api.GetBlock(block_id, &err);
        if (!row) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "block not found" : err);
        }
        const auto row_json = deps.block_with_props_to_json(*row);
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.getBlock",
            nlohmann::json{
                {"ok", true},
                {"block", row_json["block"]},
                {"properties", row_json["properties"]},
                {"updated_at", row->block.updated_at_ms}},
            nlohmann::json{{"block_id", block_id}},
            nlohmann::json{{"entity_type", "block"}, {"entity_id", block_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "node.create")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_node_id = params.value("parent_node_id", "");
      const auto node_kind = params.value("node_kind", "");
      const auto legacy_type = LegacyBlockTypeFromNodeKind(node_kind);
      if (parent_node_id.empty() || !legacy_type)
      {
        const auto response = BuildWorkspaceCommandEnvelopeResponse(
            "node.create",
            nlohmann::json{
                {"ok", false},
                {"error_code", 400},
                {"error", "node.create: missing parent_node_id or unsupported node_kind"},
            },
            nlohmann::json{{"parent_node_id", parent_node_id}},
            nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      aw::store::PropertyMap props;
      if (params.contains("content") && !params.at("content").is_null())
      {
        std::string parse_err;
        if (!deps.parse_property_map(params.at("content"), &props, &parse_err))
        {
          const auto response = BuildWorkspaceCommandEnvelopeResponse(
              "node.create",
              nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", parse_err}},
              nlohmann::json{{"parent_node_id", parent_node_id}},
              nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
          callback->Success(response.payload);
          return true;
        }
      }
      if (params.contains("meta") && !params.at("meta").is_null())
      {
        aw::store::PropertyMap meta_props;
        std::string parse_err;
        if (!deps.parse_property_map(params.at("meta"), &meta_props, &parse_err))
        {
          const auto response = BuildWorkspaceCommandEnvelopeResponse(
              "node.create",
              nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", parse_err}},
              nlohmann::json{{"parent_node_id", parent_node_id}},
              nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
          callback->Success(response.payload);
          return true;
        }
        props.insert(meta_props.begin(), meta_props.end());
      }
      const int insert_index = params.value("insert_index", -1);
      auto future = worker->Post([parent_node_id, legacy_type, node_kind, props, insert_index, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        std::string block_id;
        if (!api.CreateChildBlock(parent_node_id, *legacy_type, props, insert_index, &block_id, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "node.create",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "CreateChildBlock failed" : err}},
              nlohmann::json{{"parent_node_id", parent_node_id}, {"node_kind", node_kind}},
              nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "node.create",
            nlohmann::json{{"ok", true}, {"node_id", block_id}, {"node_kind", node_kind}},
            nlohmann::json{{"parent_node_id", parent_node_id}, {"node_kind", node_kind}},
            nlohmann::json{{"entity_type", "node"}, {"entity_id", block_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "node.move")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_node_id = params.value("parent_node_id", "");
      const auto node_id = params.value("node_id", "");
      if (parent_node_id.empty() || node_id.empty())
      {
        const auto response = BuildWorkspaceCommandEnvelopeResponse(
            "node.move",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "node.move: missing parent_node_id or node_id"}},
            nlohmann::json{{"parent_node_id", parent_node_id}},
            nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id.empty() ? nullptr : nlohmann::json(node_id)}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      const int new_index = params.value("new_index", -1);
      auto future = worker->Post([parent_node_id, node_id, new_index, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.MoveChildBlock(parent_node_id, node_id, new_index, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "node.move",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "MoveChildBlock failed" : err}},
              nlohmann::json{{"parent_node_id", parent_node_id}},
              nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "node.move",
            nlohmann::json{{"ok", true}, {"node_id", node_id}, {"parent_node_id", parent_node_id}, {"new_index", new_index}},
            nlohmann::json{{"parent_node_id", parent_node_id}},
            nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "node.setMeta" || method == "node.setContent")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto node_id = params.value("node_id", "");
      if (node_id.empty())
      {
        const auto response = BuildWorkspaceCommandEnvelopeResponse(
            method,
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", method + ": missing node_id"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      const char *field = method == "node.setMeta" ? "meta" : "content";
      aw::store::PropertyMap props;
      if (params.contains(field) && !params.at(field).is_null())
      {
        std::string parse_err;
        if (!deps.parse_property_map(params.at(field), &props, &parse_err))
        {
          const auto response = BuildWorkspaceCommandEnvelopeResponse(
              method,
              nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", parse_err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
              correlation_id,
              trace_id);
          callback->Success(response.payload);
          return true;
        }
      }
      auto future = worker->Post([method, node_id, props, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.UpdateBlockProps(node_id, props, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              method,
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "UpdateBlockProps failed" : err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            method,
            nlohmann::json{{"ok", true}, {"node_id", node_id}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "node.delete")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto node_id = params.value("node_id", "");
      if (node_id.empty())
      {
        const auto response = BuildWorkspaceCommandEnvelopeResponse(
            "node.delete",
            nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "node.delete: missing node_id"}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "node"}, {"entity_id", nullptr}},
            correlation_id,
            trace_id);
        callback->Success(response.payload);
        return true;
      }
      const bool cascade = params.value("cascade", true);
      auto future = worker->Post([node_id, cascade, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!api.DeleteBlock(node_id, cascade, &err)) {
          return BuildWorkspaceCommandEnvelopeResponse(
              "node.delete",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", err.empty() ? "DeleteBlock failed" : err}},
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
              correlation_id,
              trace_id);
        }
        return BuildWorkspaceCommandEnvelopeResponse(
            "node.delete",
            nlohmann::json{{"ok", true}, {"node_id", node_id}},
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "node"}, {"entity_id", node_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "audit.reindex")
    {
      const bool from_beginning = params.value("from_beginning", false);
      nlohmann::json details;
      details["from_beginning"] = from_beginning;
      aw::integrations::LogIndexerStatus before;
      const bool have_before = main_window->GetLogIndexerStatus(&before);
      if (have_before)
      {
        details["before"] = {{"state", before.state},
                             {"last_index_time", before.last_index_time_ms},
                             {"last_offset", before.last_offset},
                             {"last_error", before.last_error}};
      }
      const auto op_id = main_window->op_manager().Start("reindex", "Reindex requested", details);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", deps.now_iso_utc ? deps.now_iso_utc() : std::string()},
          {"level", "audit"},
          {"kind", "log_reindex_requested"},
          {"run_id", "ui"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", {{"op_id", op_id}, {"from_beginning", from_beginning}}}});
      main_window->RequestLogReindex(from_beginning);
      main_window->op_manager().UpdateMessage(op_id, "Indexer kicked; waiting for tick...");

      std::thread([main_window, op_id, have_before, before]()
                  {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        int64_t baseline = have_before ? before.last_index_time_ms : 0;
        while (std::chrono::steady_clock::now() < deadline)
        {
          aw::integrations::LogIndexerStatus now;
          if (!main_window->GetLogIndexerStatus(&now))
          {
            main_window->op_manager().Fail(op_id, 409, "log indexer not ready", "Reindex failed");
            return;
          }
          if (!now.last_error.empty() && now.state == "error")
          {
            main_window->op_manager().Fail(op_id, 500, now.last_error, "Reindex failed",
                                           {{"indexer", {{"state", now.state},
                                                         {"last_error", now.last_error}}}});
            return;
          }
          if (baseline == 0 || now.last_index_time_ms > baseline)
          {
            main_window->op_manager().Succeed(op_id, "Reindex accepted",
                                              {{"indexer", {{"state", now.state},
                                                            {"last_index_time", now.last_index_time_ms},
                                                            {"last_offset", now.last_offset},
                                                            {"last_error", now.last_error}}}});
            return;
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        main_window->op_manager().Fail(op_id, 504, "timeout waiting for indexer tick", "Reindex timeout");
      }).detach();

      const auto response = BuildWorkspaceCommandEnvelopeResponse(
          "audit.reindex",
          nlohmann::json{{"ok", true}, {"op_id", op_id}},
          nlohmann::json{{"from_beginning", from_beginning}},
          nlohmann::json{{"entity_type", "audit_indexer"}, {"entity_id", "workspace"}},
          correlation_id,
          trace_id);
      callback->Success(response.payload);
      return true;
    }

    if (method == "workspace.getOpStatus")
    {
      const auto op_id = params.value("op_id", "");
      if (op_id.empty())
      {
        callback->Failure(400, "workspace.getOpStatus: missing op_id");
        return true;
      }
      const auto st = main_window->op_manager().Get(op_id);
      if (!st)
      {
        callback->Failure(404, "operation not found");
        return true;
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["op_id"] = st->op_id;
      resp["kind"] = st->kind;
      resp["state"] = st->state;
      resp["started_at_ms"] = st->started_at_ms;
      resp["updated_at_ms"] = st->updated_at_ms;
      resp["ended_at_ms"] = st->ended_at_ms;
      resp["message"] = st->message;
      resp["details"] = st->details;
      resp["error_code"] = st->error_code;
      resp["error"] = st->error;
      const auto response = BuildWorkspaceQueryEnvelopeResponse(
          "workspace.getOpStatus",
          std::move(resp),
          nlohmann::json{{"op_id", op_id}},
          nlohmann::json{{"entity_type", "operation"}, {"entity_id", op_id}},
          correlation_id,
          trace_id);
      callback->Success(response.payload);
      return true;
    }

    if (method == "workspace.getIndexerStatus")
    {
      aw::integrations::LogIndexerStatus status;
      if (!main_window->GetLogIndexerStatus(&status))
      {
        callback->Failure(409, "log indexer not ready");
        return true;
      }
      const auto response = BuildWorkspaceQueryEnvelopeResponse(
          "workspace.getIndexerStatus",
          nlohmann::json{
              {"ok", true},
              {"state", status.state},
              {"last_index_time", status.last_index_time_ms},
              {"last_offset", status.last_offset},
              {"last_error", status.last_error}},
          nlohmann::json::object(),
          nlohmann::json{{"entity_type", "log_indexer"}, {"entity_id", "workspace-indexer"}},
          correlation_id,
          trace_id);
      callback->Success(response.payload);
      return true;
    }

    if (method == "workspace.queryRuns")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      aw::store::RunQueryParams query;
      const auto status = params.value("status", "");
      if (!status.empty()) query.status = status;
      const auto origin = params.value("origin", "");
      if (!origin.empty()) query.origin = origin;
      int limit = params.value("limit", 50);
      if (limit <= 0) limit = 50;
      if (limit > 200) limit = 200;
      query.limit = limit;
      if (params.contains("cursor") && !params.at("cursor").is_null())
      {
        std::string cursor_err;
        const auto cursor = deps.parse_run_cursor(params.at("cursor"), &cursor_err);
        if (!cursor)
        {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
        query.cursor = *cursor;
      }
      auto future = worker->Post([deps, query, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        aw::store::RunQueryResult result;
        std::string err;
        if (!api.QueryRuns(query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryRuns failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto &row : result.rows) {
          resp["rows"].push_back(deps.run_summary_to_json(row));
        }
        resp["next_cursor"] = result.next_cursor ? deps.run_cursor_to_json(*result.next_cursor)
                                                 : nlohmann::json(nullptr);
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.queryRuns",
            std::move(resp),
            nlohmann::json::object(),
            nlohmann::json{{"entity_type", "run_registry"}, {"entity_id", "workspace_runs"}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getRunDetail")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto run_id = params.value("run_id", "");
      if (run_id.empty())
      {
        callback->Failure(400, "workspace.getRunDetail: missing run_id");
        return true;
      }
      int limit = params.value("events_limit", 100);
      if (limit <= 0) limit = 100;
      if (limit > 500) limit = 500;
      std::optional<aw::store::LogEventQueryCursor> cursor;
      if (params.contains("events_cursor") && !params.at("events_cursor").is_null())
      {
        std::string cursor_err;
        cursor = deps.parse_event_cursor(params.at("events_cursor"), &cursor_err);
        if (!cursor)
        {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
      }
      auto future = worker->Post([deps, run_id, limit, cursor, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto run = api.GetBlock(run_id, &err);
        if (!run) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "run not found" : err);
        }
        std::vector<aw::store::RelationRow> rels;
        if (!api.ListRelationsFrom(run_id, "run_rebuild", &rels, &err)) {
          return ErrorResponse(500, err.empty() ? "ListRelationsFrom failed" : err);
        }
        std::vector<aw::store::BlockWithProperties> rebuilds;
        rebuilds.reserve(rels.size());
        for (const auto &rel : rels) {
          const auto rebuild = api.GetBlock(rel.to_id, &err);
          if (!rebuild) {
            if (!err.empty()) return ErrorResponse(500, err);
            continue;
          }
          rebuilds.push_back(*rebuild);
        }
        std::sort(rebuilds.begin(), rebuilds.end(),
                  [](const aw::store::BlockWithProperties &a, const aw::store::BlockWithProperties &b) {
                    if (a.block.updated_at_ms != b.block.updated_at_ms) return a.block.updated_at_ms > b.block.updated_at_ms;
                    return a.block.id > b.block.id;
                  });
        aw::store::LogEventQueryParams events_params;
        events_params.run_id = run_id;
        events_params.limit = limit;
        events_params.cursor = cursor;
        aw::store::LogEventQueryResult events;
        if (!api.QueryLogEventsByRun(events_params, &events, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryLogEventsByRun failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["run"] = deps.block_with_props_to_json(*run);
        resp["rebuilds"] = nlohmann::json::array();
        for (const auto &rebuild : rebuilds) {
          resp["rebuilds"].push_back(deps.block_with_props_to_json(rebuild));
        }
        resp["events"] = nlohmann::json::array();
        for (const auto &event_row : events.rows) {
          resp["events"].push_back(deps.log_event_row_to_json(event_row));
        }
        resp["events_next_cursor"] = events.next_cursor ? deps.event_cursor_to_json(*events.next_cursor)
                                                        : nlohmann::json(nullptr);
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.getRunDetail",
            std::move(resp),
            nlohmann::json{{"run_id", run_id}},
            nlohmann::json{{"entity_type", "run"}, {"entity_id", run_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    if (method == "workspace.getLogEventPayload")
    {
      if (!worker)
      {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto event_id = params.value("event_id", "");
      if (event_id.empty())
      {
        callback->Failure(400, "workspace.getLogEventPayload: missing event_id");
        return true;
      }
      auto future = worker->Post([deps, event_id, correlation_id, trace_id](aw::store::StoreApi &api)
                                 {
        std::string err;
        const auto payload = aw::integrations::FetchLogEventPayload(api, event_id, &err);
        if (!payload) {
          return ErrorResponse(err.empty() ? 404 : 500, err.empty() ? "event not found" : err);
        }
        return BuildWorkspaceQueryEnvelopeResponse(
            "workspace.getLogEventPayload",
            nlohmann::json{
                {"ok", true},
                {"meta", deps.log_event_row_to_json(payload->meta)},
                {"payload", payload->payload}},
            nlohmann::json{{"event_id", event_id}},
            nlohmann::json{{"entity_type", "log_event"}, {"entity_id", event_id}},
            correlation_id,
            trace_id); });
      StartAsyncResponse(callback, std::move(future), std::move(async_deps));
      return true;
    }

    return false;
  }

} // namespace aw
