#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "store/dtos.h"

namespace aw::store {

class StoreDb;

class StoreApi {
 public:
  explicit StoreApi(StoreDb* db);

  bool CreateBlock(const std::string& type, const std::optional<std::string>& parent_id,
                   const PropertyMap& props, std::string* out_block_id,
                   std::string* error);
  bool CreateChildBlock(const std::string& parent_id, const std::string& type,
                        const PropertyMap& props, int insert_index,
                        std::string* out_block_id, std::string* error);
  bool UpsertBlockRow(const BlockRow& block, std::string* error);
  std::optional<BlockWithProperties> GetBlock(const std::string& block_id,
                                              std::string* error) const;
  bool UpdateBlock(const std::string& block_id, const PropertyMap& patch_props,
                   int64_t updated_at_ms, std::string* error);
  bool UpdateBlockProps(const std::string& block_id, const PropertyMap& patch_props,
                        std::string* error);
  bool DeleteBlock(const std::string& block_id, bool cascade_children, std::string* error);
  bool ListChildren(const std::string& parent_id, std::vector<BlockRow>* out,
                    std::string* error) const;
  bool ListChildrenOrdered(const std::string& parent_id,
                           std::vector<BlockWithProperties>* out,
                           std::string* error) const;
  bool MoveChildBlock(const std::string& parent_id, const std::string& block_id,
                      int new_index, std::string* error);
  bool ReparentBlock(const std::string& block_id, const std::string& new_parent_id,
                     int insert_index, std::string* error);

  bool UpsertProperty(const std::string& block_id, const std::string& key,
                      const std::string& value_type, const std::string& value_json,
                      std::string* error);
  bool DeleteProperty(const std::string& block_id, const std::string& key,
                      std::string* error);
  bool GetProperties(const std::string& block_id, PropertyMap* out,
                     std::string* error) const;

  bool AddRelation(const std::string& from_id, const std::string& to_id,
                   const std::string& rel_type, std::string* error);
  bool RemoveRelation(const std::string& from_id, const std::string& to_id,
                      const std::string& rel_type, std::string* error);
  bool ListRelationsFrom(const std::string& from_id, const std::string& rel_type,
                         std::vector<RelationRow>* out, std::string* error) const;
  bool ListRelationsTo(const std::string& to_id, const std::string& rel_type,
                       std::vector<RelationRow>* out, std::string* error) const;
  bool ListOrphanBlocks(int limit, std::vector<BlockRow>* out, std::string* error) const;
  bool CountChildBlocks(const std::string& parent_id, int64_t* out,
                        std::string* error) const;
  bool CountRelationsForBlock(const std::string& block_id, int64_t* out_from,
                              int64_t* out_to, std::string* error) const;
  bool ListDanglingRelations(int limit, std::vector<RelationIntegrityRow>* out,
                             std::string* error) const;
  bool CountDanglingRelations(int64_t* out, std::string* error) const;
  bool RemoveDanglingRelations(int64_t* out_removed, std::string* error);

  bool RunInTransaction(const std::function<bool(StoreApi&)>& fn, std::string* error);

  bool UpsertSchema(const std::string& schema_id, const std::optional<std::string>& name,
                    const std::string& schema_json, std::string* error);
  std::optional<SchemaRow> GetSchema(const std::string& schema_id,
                                     std::string* error) const;
  bool ListSchemas(std::vector<SchemaRow>* out, std::string* error) const;
  bool GetSchemaVersion(int* version, std::string* error) const;
  bool ListSchemaVersions(std::vector<SchemaVersionRow>* out,
                          std::string* error) const;

  bool UpsertView(const std::string& view_id, const std::string& schema_id,
                  const std::optional<std::string>& name, const std::string& view_type,
                  const std::string& view_json, std::string* error);
  bool ListViews(const std::string& schema_id, std::vector<ViewRow>* out,
                 std::string* error) const;
  std::optional<ViewRow> GetView(const std::string& view_id, std::string* error) const;

  bool CreateWorkspace(const std::string& name,
                       const std::optional<std::string>& layout_version,
                       const std::optional<std::string>& ui_prefs_json,
                       bool set_default,
                       WorkspaceRow* out,
                       std::string* error);
  bool UpsertWorkspaceRow(const WorkspaceRow& row, std::string* error);
  std::optional<WorkspaceRow> GetWorkspace(const std::string& workspace_id,
                                           std::string* error) const;
  bool ListWorkspaces(std::vector<WorkspaceRow>* out, std::string* error) const;
  bool DeleteWorkspace(const std::string& workspace_id, std::string* error);
  bool SetDefaultWorkspace(const std::string& workspace_id, std::string* error);
  bool UpdateWorkspaceLastOpened(const std::string& workspace_id,
                                 int64_t last_opened_at_ms,
                                 std::string* error);

  bool CreateTab(const std::string& workspace_id, const std::string& title_last,
                 const std::string& url_last, const std::string& color,
                 const std::string& resume_state,
                 const std::optional<std::string>& last_scroll_json,
                 const std::optional<std::string>& offline_artifacts_json,
                 TabRow* out, std::string* error);
  bool UpsertTabRow(const TabRow& row, std::string* error);
  std::optional<TabRow> GetTab(const std::string& tab_id, std::string* error) const;
  bool ListTabs(const std::string& workspace_id, std::vector<TabRow>* out,
                std::string* error) const;
  bool DeleteTab(const std::string& tab_id, std::string* error);
  bool ReorderTabs(const std::string& workspace_id,
                   const std::vector<std::string>& ordered_ids,
                   std::string* error);

  bool CreatePane(const std::string& workspace_id, const std::string& tab_id,
                  double x, double y, double w, double h,
                  std::optional<int64_t> z_index, bool is_focused, PaneRow* out,
                  std::string* error);
  bool UpsertPaneRow(const PaneRow& row, std::string* error);
  std::optional<PaneRow> GetPane(const std::string& pane_id, std::string* error) const;
  bool ListPanes(const std::string& workspace_id, std::vector<PaneRow>* out,
                 std::string* error) const;
  bool DeletePane(const std::string& pane_id, std::string* error);
  bool ReorderPanes(const std::string& workspace_id,
                    const std::vector<std::string>& ordered_ids,
                    std::string* error);
  bool FocusPane(const std::string& workspace_id, const std::string& pane_id,
                 std::string* error);

  bool CreateDesktopNode(const std::string& workspace_id,
                         const std::string& node_type,
                         const std::string& state,
                         const std::optional<std::string>& title,
                         const std::optional<std::string>& url,
                         const std::optional<std::string>& note,
                         const std::optional<std::string>& color,
                         bool quick_resume_enabled,
                         const std::optional<std::string>& resume_state,
                         const std::optional<std::string>& last_scroll_json,
                         const std::optional<std::string>& offline_artifacts_json,
                         const std::optional<std::string>& parent_node_id,
                         double x, double y, double w, double h,
                         std::optional<int64_t> z_index,
                         bool is_focused,
                         const std::optional<std::string>& source_tab_id,
                         DesktopNodeRow* out,
                         std::string* error);
  bool UpsertDesktopNodeRow(const DesktopNodeRow& row, std::string* error);
  std::optional<DesktopNodeRow> GetDesktopNode(const std::string& node_id,
                                               std::string* error) const;
  bool ListDesktopNodes(const std::string& workspace_id,
                        std::vector<DesktopNodeRow>* out,
                        std::string* error) const;
  bool DeleteDesktopNode(const std::string& node_id, std::string* error);
  bool ReorderDesktopNodes(const std::string& workspace_id,
                           const std::vector<std::string>& ordered_ids,
                           std::string* error);
  bool FocusDesktopNode(const std::string& workspace_id,
                        const std::string& node_id,
                        std::string* error);

  bool CreateDesktopEdge(const std::string& workspace_id,
                         const std::string& from_node_id,
                         const std::string& to_node_id,
                         const std::string& relation_type,
                         const std::optional<std::string>& label,
                         const std::optional<std::string>& source_url,
                         const std::optional<std::string>& source_anchor_text,
                         bool weakened,
                         bool broken,
                         DesktopEdgeRow* out,
                         std::string* error);
  bool UpsertDesktopEdgeRow(const DesktopEdgeRow& row, std::string* error);
  std::optional<DesktopEdgeRow> GetDesktopEdge(const std::string& edge_id,
                                               std::string* error) const;
  bool ListDesktopEdges(const std::string& workspace_id,
                        std::vector<DesktopEdgeRow>* out,
                        std::string* error) const;
  bool DeleteDesktopEdge(const std::string& edge_id, std::string* error);

  bool CreateFolderItem(const std::string& folder_id,
                        std::optional<int64_t> item_order,
                        const std::optional<std::string>& snapshot_ref,
                        const std::optional<std::string>& title,
                        const std::optional<std::string>& url,
                        FolderItemRow* out,
                        std::string* error);
  bool UpsertFolderItemRow(const FolderItemRow& row, std::string* error);
  bool ListFolderItems(const std::string& folder_id,
                       std::vector<FolderItemRow>* out,
                       std::string* error) const;
  bool DeleteFolderItem(const std::string& folder_id,
                        const std::string& item_id,
                        std::string* error);

  bool ListLegacyNodeMappings(const std::string& workspace_id,
                              std::vector<LegacyNodeMapRow>* out,
                              std::string* error) const;

  bool CreateEnvironment(const std::string& name,
                         bool set_default,
                         EnvironmentRow* out,
                         std::string* error);
  bool UpsertEnvironmentRow(const EnvironmentRow& row, std::string* error);
  std::optional<EnvironmentRow> GetEnvironment(const std::string& env_id,
                                               std::string* error) const;
  bool ListEnvironments(std::vector<EnvironmentRow>* out, std::string* error) const;
  bool SetDefaultEnvironment(const std::string& env_id, std::string* error);
  bool DeleteEnvironment(const std::string& env_id, std::string* error);
  bool BindPaneToEnvironment(const std::string& pane_id,
                             const std::string& env_id,
                             PaneEnvBindingRow* out,
                             std::string* error);
  std::optional<PaneEnvBindingRow> GetPaneEnvironmentBinding(const std::string& pane_id,
                                                             std::string* error) const;
  bool ListPaneEnvironmentBindings(std::vector<PaneEnvBindingRow>* out,
                                   std::string* error) const;

  bool QueryView(const std::string& view_id, const ViewQueryParams& params,
                 ViewQueryResult* out, std::string* error) const;

  bool QueryRuns(const RunQueryParams& params, RunQueryResult* out,
                 std::string* error) const;
  bool QueryLogEventsByRun(const LogEventQueryParams& params,
                           LogEventQueryResult* out, std::string* error) const;

  std::optional<LogIndexStateRow> GetLogIndexState(const std::string& source,
                                                   std::string* error) const;
  bool ListLogIndexStates(std::vector<LogIndexStateRow>* out, std::string* error) const;
  bool UpsertLogIndexState(const LogIndexStateRow& state, std::string* error);
  bool InsertLogEventIndex(const LogEventIndexRow& row, std::string* error);
  std::optional<LogEventIndexRow> GetLogEventIndex(const std::string& event_id,
                                                   std::string* error) const;
  bool CountLogEventIndexBySource(const std::string& source, int64_t* out,
                                  std::string* error) const;

 private:
  StoreDb* db_ = nullptr;
};

}  // namespace aw::store
