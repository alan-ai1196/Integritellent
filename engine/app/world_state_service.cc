#include "app/world_state_service.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "contracts/envelope.h"
#include "store/store_api.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

    nlohmann::json ParseJsonOrNull(const std::optional<std::string> &value)
    {
      if (!value || value->empty())
      {
        return nullptr;
      }
      try
      {
        return util::ParseJsonStrict(*value);
      }
      catch (...)
      {
        return nullptr;
      }
    }

    nlohmann::json WorkspaceRowToJson(const aw::store::WorkspaceRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["name"] = row.name;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      out["last_opened_at_ms"] = row.last_opened_at_ms;
      out["is_default"] = row.is_default;
      out["layout_version"] = row.layout_version ? nlohmann::json(*row.layout_version) : nlohmann::json(nullptr);
      out["ui_prefs"] = ParseJsonOrNull(row.ui_prefs_json);
      return out;
    }

    nlohmann::json DesktopNodeRowToJson(const aw::store::DesktopNodeRow &row)
    {
      nlohmann::json out;
      out["node_id"] = row.node_id;
      out["workspace_id"] = row.workspace_id;
      out["node_type"] = row.node_type;
      out["state"] = row.state;
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["note"] = row.note ? nlohmann::json(*row.note) : nlohmann::json(nullptr);
      out["color"] = row.color ? nlohmann::json(*row.color) : nlohmann::json(nullptr);
      out["quick_resume_enabled"] = row.quick_resume_enabled;
      out["resume_state"] = row.resume_state ? nlohmann::json(*row.resume_state) : nlohmann::json(nullptr);
      out["last_scroll"] = ParseJsonOrNull(row.last_scroll_json);
      out["offline_artifacts"] = ParseJsonOrNull(row.offline_artifacts_json);
      out["parent_node_id"] = row.parent_node_id ? nlohmann::json(*row.parent_node_id) : nlohmann::json(nullptr);
      out["x"] = row.x;
      out["y"] = row.y;
      out["w"] = row.w;
      out["h"] = row.h;
      out["z_index"] = row.z_index;
      out["is_focused"] = row.is_focused;
      out["source_tab_id"] = row.source_tab_id ? nlohmann::json(*row.source_tab_id) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json DesktopEdgeRowToJson(const aw::store::DesktopEdgeRow &row)
    {
      nlohmann::json out;
      out["edge_id"] = row.edge_id;
      out["workspace_id"] = row.workspace_id;
      out["from_node_id"] = row.from_node_id;
      out["to_node_id"] = row.to_node_id;
      out["relation_type"] = row.relation_type;
      out["label"] = row.label ? nlohmann::json(*row.label) : nlohmann::json(nullptr);
      out["source_url"] = row.source_url ? nlohmann::json(*row.source_url) : nlohmann::json(nullptr);
      out["source_anchor_text"] = row.source_anchor_text ? nlohmann::json(*row.source_anchor_text) : nlohmann::json(nullptr);
      out["weakened"] = row.weakened;
      out["broken"] = row.broken;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json FolderItemRowToJson(const aw::store::FolderItemRow &row)
    {
      nlohmann::json out;
      out["folder_id"] = row.folder_id;
      out["item_id"] = row.item_id;
      out["item_order"] = row.item_order;
      out["snapshot_ref"] = row.snapshot_ref ? nlohmann::json(*row.snapshot_ref) : nlohmann::json(nullptr);
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json LegacyNodeMapRowToJson(const aw::store::LegacyNodeMapRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["legacy_kind"] = row.legacy_kind;
      out["legacy_id"] = row.legacy_id;
      out["node_id"] = row.node_id;
      out["migrated_at_ms"] = row.migrated_at_ms;
      return out;
    }

  } // namespace

  IpcResponse BuildWorldStateServiceResponse(store::StoreApi &api,
                                             const std::string &requested_workspace_id,
                                             const WorldStateServiceDeps &deps,
                                             WorldStateQueryEnvelopeOptions envelope_options)
  {
    std::string err;
    std::vector<aw::store::WorkspaceRow> workspaces;
    if (!api.ListWorkspaces(&workspaces, &err))
    {
      return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
    }

    std::string workspace_id = requested_workspace_id;
    if (workspace_id.empty())
    {
      const auto settings = deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object();
      if (settings.contains("last_workspace_id") &&
          settings.at("last_workspace_id").is_string())
      {
        workspace_id = settings.at("last_workspace_id").get<std::string>();
      }
    }
    if (workspace_id.empty())
    {
      for (const auto &ws : workspaces)
      {
        if (ws.is_default)
        {
          workspace_id = ws.workspace_id;
          break;
        }
      }
    }
    if (workspace_id.empty() && !workspaces.empty())
    {
      workspace_id = workspaces.front().workspace_id;
    }

    if (!workspace_id.empty())
    {
      const auto found = std::any_of(
          workspaces.begin(), workspaces.end(),
          [&](const aw::store::WorkspaceRow &ws)
          { return ws.workspace_id == workspace_id; });
      if (!found)
      {
        workspace_id.clear();
        for (const auto &ws : workspaces)
        {
          if (ws.is_default)
          {
            workspace_id = ws.workspace_id;
            break;
          }
        }
        if (workspace_id.empty() && !workspaces.empty())
        {
          workspace_id = workspaces.front().workspace_id;
        }
      }
    }

    std::vector<aw::store::DesktopNodeRow> nodes;
    std::vector<aw::store::DesktopEdgeRow> edges;
    std::vector<aw::store::LegacyNodeMapRow> legacy_maps;
    nlohmann::json folder_items = nlohmann::json::object();

    if (!workspace_id.empty())
    {
      if (!api.ListDesktopNodes(workspace_id, &nodes, &err))
      {
        return ErrorResponse(500, err.empty() ? "ListDesktopNodes failed" : err);
      }
      if (!api.ListDesktopEdges(workspace_id, &edges, &err))
      {
        return ErrorResponse(500, err.empty() ? "ListDesktopEdges failed" : err);
      }
      if (!api.ListLegacyNodeMappings(workspace_id, &legacy_maps, &err))
      {
        return ErrorResponse(500, err.empty() ? "ListLegacyNodeMappings failed" : err);
      }
      for (const auto &node : nodes)
      {
        if (node.node_type != "folder")
        {
          continue;
        }
        std::vector<aw::store::FolderItemRow> items;
        if (!api.ListFolderItems(node.node_id, &items, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListFolderItems failed" : err);
        }
        folder_items[node.node_id] = nlohmann::json::array();
        for (const auto &item : items)
        {
          folder_items[node.node_id].push_back(FolderItemRowToJson(item));
        }
      }
    }

    nlohmann::json resp;
    resp["ok"] = true;
    resp["contract_version"] = "vnext-1";
    resp["workspaces"] = nlohmann::json::array();
    for (const auto &ws : workspaces)
    {
      resp["workspaces"].push_back(WorkspaceRowToJson(ws));
    }
    resp["workspace_id"] = workspace_id.empty() ? nlohmann::json(nullptr)
                                                : nlohmann::json(workspace_id);
    resp["nodes"] = nlohmann::json::array();
    for (const auto &node : nodes)
    {
      resp["nodes"].push_back(DesktopNodeRowToJson(node));
    }
    resp["edges"] = nlohmann::json::array();
    for (const auto &edge : edges)
    {
      resp["edges"].push_back(DesktopEdgeRowToJson(edge));
    }
    resp["folder_items"] = folder_items;
    resp["legacy_mappings"] = nlohmann::json::array();
    for (const auto &mapping : legacy_maps)
    {
      resp["legacy_mappings"].push_back(LegacyNodeMapRowToJson(mapping));
    }

    nlohmann::json context = nlohmann::json::object();
    if (!workspace_id.empty())
    {
      context["workspace_id"] = workspace_id;
    }
    nlohmann::json meta = nlohmann::json{
        {"query_name", "world.state.query"},
    };
    if (envelope_options.trace_id && !envelope_options.trace_id->empty())
    {
      meta["trace_id"] = *envelope_options.trace_id;
    }
    auto envelope = aw::engine::contracts::MakeEnvelope(
        "query",
        "world.state",
        aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
        aw::engine::contracts::EnvelopeActor{"system", "world-runtime"},
        std::move(context),
        nlohmann::json{
            {"entity_type", workspace_id.empty() ? "world" : "workspace"},
            {"entity_id", workspace_id.empty() ? nlohmann::json(nullptr)
                                                : nlohmann::json(workspace_id)},
        },
        std::move(resp),
        std::move(meta),
        std::move(envelope_options.correlation_id),
        std::move(envelope_options.causation_id),
        "qry");
    return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
  }

  IpcResponse ApplyWorldStateAction(store::StoreApi &api,
                                    const nlohmann::json &action,
                                    const WorldStateServiceDeps &deps)
  {
    auto opt_string = [&](const nlohmann::json &obj, const char *key)
        -> std::optional<std::string>
    {
      if (!obj.contains(key) || obj.at(key).is_null())
      {
        return std::nullopt;
      }
      if (!obj.at(key).is_string())
      {
        return std::nullopt;
      }
      return obj.at(key).get<std::string>();
    };

    auto opt_json_string = [&](const nlohmann::json &obj, const char *key,
                               std::string *error) -> std::optional<std::string>
    {
      if (!obj.contains(key) || obj.at(key).is_null())
      {
        return std::nullopt;
      }
      try
      {
        return aw::util::DumpCanonical(obj.at(key));
      }
      catch (const std::exception &e)
      {
        if (error)
        {
          *error = e.what();
        }
        return std::nullopt;
      }
    };

    const auto action_type = action.value("type", "");
    if (action_type.empty())
    {
      return ErrorResponse(400, "action.type is required");
    }
    if (action.contains("correlation_id") &&
        !action.at("correlation_id").is_null() &&
        !action.at("correlation_id").is_string())
    {
      return ErrorResponse(400, "action.correlation_id must be string or null");
    }
    const auto correlation_id = opt_string(action, "correlation_id");

    std::string err;
    nlohmann::json resp;
    resp["ok"] = true;
    resp["contract_version"] = "vnext-1";
    resp["action_type"] = action_type;
    if (correlation_id)
    {
      resp["correlation_id"] = *correlation_id;
    }
    const int64_t updated_at_ms = deps.now_unix_ms ? deps.now_unix_ms() : 0;

    if (action_type == "node.create")
    {
      const auto workspace_id = action.value("workspace_id", "");
      const auto node_type = action.value("node_type", "pane");
      const auto state = action.value("state", "open");
      if (workspace_id.empty())
      {
        return ErrorResponse(400, "node.create: workspace_id is required");
      }
      std::string last_scroll_err;
      const auto last_scroll_json =
          opt_json_string(action, "last_scroll", &last_scroll_err);
      if (!last_scroll_err.empty())
      {
        return ErrorResponse(400, "node.create: last_scroll " + last_scroll_err);
      }
      std::string offline_artifacts_err;
      const auto offline_artifacts_json =
          opt_json_string(action, "offline_artifacts", &offline_artifacts_err);
      if (!offline_artifacts_err.empty())
      {
        return ErrorResponse(400,
                             "node.create: offline_artifacts " + offline_artifacts_err);
      }
      aw::store::DesktopNodeRow row;
      if (!api.CreateDesktopNode(
              workspace_id, node_type, state,
              opt_string(action, "title"),
              opt_string(action, "url"),
              opt_string(action, "note"),
              opt_string(action, "color"),
              action.value("quick_resume_enabled", false),
              opt_string(action, "resume_state"),
              last_scroll_json,
              offline_artifacts_json,
              opt_string(action, "parent_node_id"),
              action.value("x", 0.0),
              action.value("y", 0.0),
              action.value("w", 960.0),
              action.value("h", 640.0),
              action.contains("z_index")
                  ? std::optional<int64_t>(action.value("z_index", 0ll))
                  : std::nullopt,
              action.value("is_focused", false),
              opt_string(action, "source_tab_id"),
              &row, &err))
      {
        return ErrorResponse(500, err.empty() ? "CreateDesktopNode failed" : err);
      }
      resp["node"] = DesktopNodeRowToJson(row);
      return OkResponse(resp);
    }

    if (action_type == "node.update")
    {
      const auto node_id = action.value("node_id", "");
      if (node_id.empty())
      {
        return ErrorResponse(400, "node.update: node_id is required");
      }
      auto row = api.GetDesktopNode(node_id, &err);
      if (!row)
      {
        if (err.empty())
        {
          return ErrorResponse(404, "node not found");
        }
        return ErrorResponse(500, err);
      }

      if (action.contains("state"))
      {
        if (!action.at("state").is_string())
        {
          return ErrorResponse(400, "node.update: state must be string");
        }
        row->state = action.at("state").get<std::string>();
      }
      if (action.contains("node_type"))
      {
        if (!action.at("node_type").is_string())
        {
          return ErrorResponse(400, "node.update: node_type must be string");
        }
        row->node_type = action.at("node_type").get<std::string>();
      }
      if (action.contains("title"))
      {
        row->title = opt_string(action, "title");
      }
      if (action.contains("url"))
      {
        row->url = opt_string(action, "url");
      }
      if (action.contains("note"))
      {
        row->note = opt_string(action, "note");
      }
      if (action.contains("color"))
      {
        row->color = opt_string(action, "color");
      }
      if (action.contains("quick_resume_enabled"))
      {
        if (!action.at("quick_resume_enabled").is_boolean())
        {
          return ErrorResponse(400, "node.update: quick_resume_enabled must be boolean");
        }
        row->quick_resume_enabled = action.at("quick_resume_enabled").get<bool>();
      }
      if (action.contains("resume_state"))
      {
        row->resume_state = opt_string(action, "resume_state");
      }
      if (action.contains("last_scroll"))
      {
        std::string last_scroll_err;
        const auto last_scroll_json =
            opt_json_string(action, "last_scroll", &last_scroll_err);
        if (!last_scroll_err.empty())
        {
          return ErrorResponse(400, "node.update: last_scroll " + last_scroll_err);
        }
        row->last_scroll_json = last_scroll_json;
      }
      if (action.contains("offline_artifacts"))
      {
        std::string offline_artifacts_err;
        const auto offline_artifacts_json =
            opt_json_string(action, "offline_artifacts", &offline_artifacts_err);
        if (!offline_artifacts_err.empty())
        {
          return ErrorResponse(400,
                               "node.update: offline_artifacts " + offline_artifacts_err);
        }
        row->offline_artifacts_json = offline_artifacts_json;
      }
      if (action.contains("parent_node_id"))
      {
        row->parent_node_id = opt_string(action, "parent_node_id");
      }
      if (action.contains("x"))
      {
        row->x = action.value("x", row->x);
      }
      if (action.contains("y"))
      {
        row->y = action.value("y", row->y);
      }
      if (action.contains("w"))
      {
        row->w = action.value("w", row->w);
      }
      if (action.contains("h"))
      {
        row->h = action.value("h", row->h);
      }
      if (action.contains("z_index"))
      {
        row->z_index = action.value("z_index", row->z_index);
      }
      if (action.contains("is_focused"))
      {
        row->is_focused = action.value("is_focused", row->is_focused);
      }
      if (action.contains("source_tab_id"))
      {
        row->source_tab_id = opt_string(action, "source_tab_id");
      }
      row->updated_at_ms = updated_at_ms;
      if (!api.UpsertDesktopNodeRow(*row, &err))
      {
        return ErrorResponse(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
      }
      resp["node"] = DesktopNodeRowToJson(*row);
      return OkResponse(resp);
    }

    if (action_type == "node.delete")
    {
      const auto node_id = action.value("node_id", "");
      if (node_id.empty())
      {
        return ErrorResponse(400, "node.delete: node_id is required");
      }
      auto row = api.GetDesktopNode(node_id, &err);
      if (!row)
      {
        if (err.empty())
        {
          return ErrorResponse(404, "node not found");
        }
        return ErrorResponse(500, err);
      }
      const auto deleted_node = DesktopNodeRowToJson(*row);
      if (!api.DeleteDesktopNode(node_id, &err))
      {
        return ErrorResponse(500, err.empty() ? "DeleteDesktopNode failed" : err);
      }
      resp["deleted_node_id"] = node_id;
      resp["deleted_node"] = deleted_node;
      return OkResponse(resp);
    }

    if (action_type == "edge.create")
    {
      const auto workspace_id = action.value("workspace_id", "");
      const auto from_node_id = action.value("from_node_id", "");
      const auto to_node_id = action.value("to_node_id", "");
      if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
      {
        return ErrorResponse(400, "edge.create: workspace_id/from_node_id/to_node_id required");
      }
      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(
              workspace_id, from_node_id, to_node_id,
              action.value("relation_type", "reference"),
              opt_string(action, "label"),
              opt_string(action, "source_url"),
              opt_string(action, "source_anchor_text"),
              action.value("weakened", false),
              action.value("broken", false),
              &edge, &err))
      {
        return ErrorResponse(500, err.empty() ? "CreateDesktopEdge failed" : err);
      }
      resp["edge"] = DesktopEdgeRowToJson(edge);
      return OkResponse(resp);
    }

    if (action_type == "edge.update")
    {
      const auto edge_id = action.value("edge_id", "");
      if (edge_id.empty())
      {
        return ErrorResponse(400, "edge.update: edge_id is required");
      }
      auto edge = api.GetDesktopEdge(edge_id, &err);
      if (!edge)
      {
        if (err.empty())
        {
          return ErrorResponse(404, "edge not found");
        }
        return ErrorResponse(500, err);
      }

      if (action.contains("label"))
      {
        edge->label = opt_string(action, "label");
      }
      if (action.contains("source_url"))
      {
        edge->source_url = opt_string(action, "source_url");
      }
      if (action.contains("source_anchor_text"))
      {
        edge->source_anchor_text = opt_string(action, "source_anchor_text");
      }
      if (action.contains("weakened"))
      {
        edge->weakened = action.value("weakened", edge->weakened);
      }
      if (action.contains("broken"))
      {
        edge->broken = action.value("broken", edge->broken);
      }
      edge->updated_at_ms = updated_at_ms;
      if (!api.UpsertDesktopEdgeRow(*edge, &err))
      {
        return ErrorResponse(500, err.empty() ? "UpsertDesktopEdgeRow failed" : err);
      }
      resp["edge"] = DesktopEdgeRowToJson(*edge);
      return OkResponse(resp);
    }

    if (action_type == "edge.delete")
    {
      const auto edge_id = action.value("edge_id", "");
      if (edge_id.empty())
      {
        return ErrorResponse(400, "edge.delete: edge_id is required");
      }
      if (!api.DeleteDesktopEdge(edge_id, &err))
      {
        return ErrorResponse(500, err.empty() ? "DeleteDesktopEdge failed" : err);
      }
      resp["deleted_edge_id"] = edge_id;
      return OkResponse(resp);
    }

    return ErrorResponse(400, "unsupported vnext action: " + action_type);
  }

} // namespace aw
