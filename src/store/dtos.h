#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace aw::store {

struct BlockRow {
  std::string id;
  std::string type;
  std::optional<std::string> parent_id;
  int64_t position = 0;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct PropertyRow {
  std::string block_id;
  std::string key;
  std::string value_type;
  std::string value_json;
};

struct RelationRow {
  std::string from_id;
  std::string to_id;
  std::string rel_type;
};

struct RelationIntegrityRow {
  RelationRow relation;
  bool missing_from = false;
  bool missing_to = false;
};

struct SchemaRow {
  std::string schema_id;
  std::optional<std::string> name;
  std::string schema_json;
};

struct SchemaVersionRow {
  int version = 0;
  int64_t applied_at_ms = 0;
};

struct ViewRow {
  std::string view_id;
  std::string schema_id;
  std::optional<std::string> name;
  std::string view_type;
  std::string view_json;
};

struct WorkspaceRow {
  std::string workspace_id;
  std::string name;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
  int64_t last_opened_at_ms = 0;
  bool is_default = false;
  std::optional<std::string> layout_version;
  std::optional<std::string> ui_prefs_json;
};

struct TabRow {
  std::string tab_id;
  std::string workspace_id;
  std::string title_last;
  std::string url_last;
  std::string color;
  std::string resume_state;
  std::optional<std::string> last_scroll_json;
  std::optional<std::string> offline_artifacts_json;
  int64_t position = 0;
};

struct PaneRow {
  std::string pane_id;
  std::string workspace_id;
  std::string tab_id;
  std::string note;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  int64_t z_index = 0;
  bool is_focused = false;
};

struct DesktopNodeRow {
  std::string node_id;
  std::string workspace_id;
  std::string node_type;
  std::string state;
  std::optional<std::string> title;
  std::optional<std::string> url;
  std::optional<std::string> note;
  std::optional<std::string> color;
  bool quick_resume_enabled = false;
  std::optional<std::string> resume_state;
  std::optional<std::string> last_scroll_json;
  std::optional<std::string> offline_artifacts_json;
  std::optional<std::string> parent_node_id;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  int64_t z_index = 0;
  bool is_focused = false;
  std::optional<std::string> source_tab_id;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct FolderItemRow {
  std::string folder_id;
  std::string item_id;
  int64_t item_order = 0;
  std::optional<std::string> snapshot_ref;
  std::optional<std::string> title;
  std::optional<std::string> url;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct DesktopEdgeRow {
  std::string edge_id;
  std::string workspace_id;
  std::string from_node_id;
  std::string to_node_id;
  std::string relation_type;
  std::optional<std::string> label;
  std::optional<std::string> source_url;
  std::optional<std::string> source_anchor_text;
  bool weakened = false;
  bool broken = false;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct LegacyNodeMapRow {
  std::string workspace_id;
  std::string legacy_kind;
  std::string legacy_id;
  std::string node_id;
  int64_t migrated_at_ms = 0;
};

struct EnvironmentRow {
  std::string env_id;
  std::string name;
  bool is_default = false;
  std::optional<std::string> metadata_json;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct PaneEnvBindingRow {
  std::string pane_id;
  std::string env_id;
  int64_t created_at_ms = 0;
  int64_t updated_at_ms = 0;
};

struct PropertyValue {
  std::string value_type;
  std::string value_json;
};

using PropertyMap = std::map<std::string, PropertyValue>;

struct BlockWithProperties {
  BlockRow block;
  PropertyMap properties;
};

struct QueryCursor {
  int64_t updated_at_ms = 0;
  std::string id;
};

struct RunQueryParams {
  std::optional<std::string> status;
  std::optional<std::string> origin;
  int limit = 50;
  std::optional<QueryCursor> cursor;
};

struct RunQueryResult {
  std::vector<BlockWithProperties> rows;
  std::optional<QueryCursor> next_cursor;
};

struct ViewQueryParams {
  int limit = 50;
  std::optional<QueryCursor> cursor;
  std::optional<std::string> workspace_id;
};

struct ViewQueryRow {
  std::string block_id;
  int64_t updated_at_ms = 0;
  std::vector<std::optional<std::string>> values_json;
};

struct ViewQueryResult {
  std::string schema_id;
  std::vector<std::string> columns;
  std::vector<ViewQueryRow> rows;
  std::optional<QueryCursor> next_cursor;
};

struct LogIndexStateRow {
  std::string source;
  std::string file_path;
  int64_t last_offset = 0;
  int64_t updated_at_ms = 0;
};

struct LogEventIndexRow {
  std::string event_id;
  std::string source;
  std::string file_path;
  int64_t file_offset = 0;
  int64_t byte_len = 0;
  std::string payload_hash;
  int64_t ts_ms = 0;
  std::string event_type;
  std::optional<std::string> run_id;
  std::optional<int64_t> event_seq;
  std::optional<std::string> summary;
};

struct LogEventQueryCursor {
  int64_t ts_ms = 0;
  std::string event_id;
};

struct LogEventQueryParams {
  std::string run_id;
  int limit = 100;
  std::optional<LogEventQueryCursor> cursor;
};

struct LogEventQueryResult {
  std::vector<LogEventIndexRow> rows;
  std::optional<LogEventQueryCursor> next_cursor;
};

}  // namespace aw::store
