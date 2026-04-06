#include "store/store_db.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>

#include "spdlog/spdlog.h"
#include "sqlite3.h"
#include "util/fs.h"

namespace aw::store
{
  namespace
  {

    struct MigrationDef
    {
      int version;
      const char *name;
      const char *sql;
    };

    const char kMigration001[] = R"sql(-- 001_init.sql
CREATE TABLE IF NOT EXISTS blocks (
  id TEXT PRIMARY KEY,
  type TEXT NOT NULL,
  parent_id TEXT NULL,
  created_at INTEGER,
  updated_at INTEGER
);

CREATE TABLE IF NOT EXISTS properties (
  block_id TEXT NOT NULL,
  key TEXT NOT NULL,
  value_type TEXT NOT NULL,
  value_json TEXT NOT NULL,
  PRIMARY KEY (block_id, key)
);

CREATE TABLE IF NOT EXISTS relations (
  from_block_id TEXT NOT NULL,
  to_block_id TEXT NOT NULL,
  rel_type TEXT NOT NULL,
  PRIMARY KEY (from_block_id, to_block_id, rel_type)
);

CREATE TABLE IF NOT EXISTS schemas (
  schema_id TEXT PRIMARY KEY,
  name TEXT,
  schema_json TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS views (
  view_id TEXT PRIMARY KEY,
  schema_id TEXT NOT NULL,
  name TEXT,
  view_type TEXT NOT NULL,
  view_json TEXT NOT NULL
);
)sql";

    const char kMigration002[] = R"sql(-- 002_indexes.sql
CREATE INDEX IF NOT EXISTS idx_blocks_type_updated_at ON blocks(type, updated_at);
CREATE INDEX IF NOT EXISTS idx_relations_from_type ON relations(from_block_id, rel_type);
CREATE INDEX IF NOT EXISTS idx_relations_to_type ON relations(to_block_id, rel_type);
CREATE INDEX IF NOT EXISTS idx_properties_key ON properties(key);
)sql";

    const char kMigration003[] = R"sql(-- 003_log_indexer.sql
CREATE TABLE IF NOT EXISTS log_index_state (
  source TEXT PRIMARY KEY,
  file_path TEXT NOT NULL,
  last_offset INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS log_event_index (
  event_id TEXT PRIMARY KEY,
  source TEXT NOT NULL,
  file_path TEXT NOT NULL,
  file_offset INTEGER NOT NULL,
  byte_len INTEGER NOT NULL,
  payload_hash TEXT NOT NULL,
  ts_ms INTEGER NOT NULL,
  event_type TEXT NOT NULL,
  run_id TEXT NULL,
  event_seq INTEGER NULL,
  summary TEXT NULL
);

CREATE INDEX IF NOT EXISTS idx_log_event_index_run_ts ON log_event_index(run_id, ts_ms);
CREATE INDEX IF NOT EXISTS idx_log_event_index_type_ts ON log_event_index(event_type, ts_ms);
)sql";

    const char kMigration004[] = R"sql(-- 004_blocks_position.sql
ALTER TABLE blocks ADD COLUMN position INTEGER NOT NULL DEFAULT 0;
CREATE INDEX IF NOT EXISTS idx_blocks_parent_position ON blocks(parent_id, position);
)sql";

    const char kMigration005[] = R"sql(-- 005_guardrails.sql
CREATE INDEX IF NOT EXISTS idx_properties_block_key ON properties(block_id, key);
CREATE INDEX IF NOT EXISTS idx_log_event_index_file_offset ON log_event_index(file_path, file_offset);
)sql";

    // NOTE: Some older builds used the same migration version numbers with
    // different contents. In the wild this can leave a workspace DB that has a
    // high schema_version but is missing the log indexer tables.
    //
    // This migration is a safe, idempotent backfill to ensure the tables and
    // indexes required by LogIndexer exist.
    const char kMigration006[] = R"sql(-- 006_log_indexer_backfill.sql
CREATE TABLE IF NOT EXISTS log_index_state (
  source TEXT PRIMARY KEY,
  file_path TEXT NOT NULL,
  last_offset INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS log_event_index (
  event_id TEXT PRIMARY KEY,
  source TEXT NOT NULL,
  file_path TEXT NOT NULL,
  file_offset INTEGER NOT NULL,
  byte_len INTEGER NOT NULL,
  payload_hash TEXT NOT NULL,
  ts_ms INTEGER NOT NULL,
  event_type TEXT NOT NULL,
  run_id TEXT NULL,
  event_seq INTEGER NULL,
  summary TEXT NULL
);

CREATE INDEX IF NOT EXISTS idx_log_event_index_run_ts ON log_event_index(run_id, ts_ms);
CREATE INDEX IF NOT EXISTS idx_log_event_index_type_ts ON log_event_index(event_type, ts_ms);
CREATE INDEX IF NOT EXISTS idx_log_event_index_file_offset ON log_event_index(file_path, file_offset);
)sql";

    const char kMigration007[] = R"sql(-- 007_workbench.sql
CREATE TABLE IF NOT EXISTS workspaces (
  workspace_id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL,
  last_opened_at_ms INTEGER NOT NULL,
  is_default INTEGER NOT NULL DEFAULT 0,
  layout_version TEXT NULL,
  ui_prefs TEXT NULL
);

CREATE INDEX IF NOT EXISTS idx_workspaces_last_opened ON workspaces(last_opened_at_ms);
CREATE INDEX IF NOT EXISTS idx_workspaces_is_default ON workspaces(is_default);

CREATE TABLE IF NOT EXISTS tabs (
  tab_id TEXT PRIMARY KEY,
  workspace_id TEXT NOT NULL,
  title_last TEXT NULL,
  url_last TEXT NULL,
  color TEXT NULL,
  resume_state TEXT NOT NULL,
  last_scroll TEXT NULL,
  offline_artifacts TEXT NULL,
  position INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_tabs_workspace_id ON tabs(workspace_id);
CREATE INDEX IF NOT EXISTS idx_tabs_workspace_position ON tabs(workspace_id, position);

CREATE TABLE IF NOT EXISTS panes (
  pane_id TEXT PRIMARY KEY,
  workspace_id TEXT NOT NULL,
  tab_id TEXT NOT NULL,
  x REAL NOT NULL,
  y REAL NOT NULL,
  w REAL NOT NULL,
  h REAL NOT NULL,
  z_index INTEGER NOT NULL DEFAULT 0,
  is_focused INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_panes_workspace_id ON panes(workspace_id);
CREATE INDEX IF NOT EXISTS idx_panes_tab_id ON panes(tab_id);
CREATE INDEX IF NOT EXISTS idx_panes_workspace_z ON panes(workspace_id, z_index);
)sql";

    const char kMigration008[] = R"sql(-- 008_pane_note.sql
ALTER TABLE panes ADD COLUMN note TEXT;
)sql";

    const char kMigration009[] = R"sql(-- 009_unified_nodes.sql
CREATE TABLE IF NOT EXISTS desktop_nodes (
  node_id TEXT PRIMARY KEY,
  workspace_id TEXT NOT NULL,
  node_type TEXT NOT NULL,
  state TEXT NOT NULL DEFAULT 'open',
  title TEXT NULL,
  url TEXT NULL,
  note TEXT NULL,
  color TEXT NULL,
  resume_state TEXT NULL,
  last_scroll TEXT NULL,
  offline_artifacts TEXT NULL,
  parent_node_id TEXT NULL,
  x REAL NOT NULL DEFAULT 0,
  y REAL NOT NULL DEFAULT 0,
  w REAL NOT NULL DEFAULT 960,
  h REAL NOT NULL DEFAULT 640,
  z_index INTEGER NOT NULL DEFAULT 0,
  is_focused INTEGER NOT NULL DEFAULT 0,
  source_tab_id TEXT NULL,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_desktop_nodes_workspace ON desktop_nodes(workspace_id);
CREATE INDEX IF NOT EXISTS idx_desktop_nodes_workspace_z ON desktop_nodes(workspace_id, z_index);
CREATE INDEX IF NOT EXISTS idx_desktop_nodes_workspace_type ON desktop_nodes(workspace_id, node_type);
CREATE INDEX IF NOT EXISTS idx_desktop_nodes_workspace_state ON desktop_nodes(workspace_id, state);
CREATE INDEX IF NOT EXISTS idx_desktop_nodes_parent ON desktop_nodes(parent_node_id);

CREATE TABLE IF NOT EXISTS folder_items (
  folder_id TEXT NOT NULL,
  item_id TEXT NOT NULL,
  item_order INTEGER NOT NULL DEFAULT 0,
  snapshot_ref TEXT NULL,
  title TEXT NULL,
  url TEXT NULL,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL,
  PRIMARY KEY (folder_id, item_id)
);

CREATE INDEX IF NOT EXISTS idx_folder_items_order ON folder_items(folder_id, item_order);

CREATE TABLE IF NOT EXISTS desktop_edges (
  edge_id TEXT PRIMARY KEY,
  workspace_id TEXT NOT NULL,
  from_node_id TEXT NOT NULL,
  to_node_id TEXT NOT NULL,
  relation_type TEXT NOT NULL DEFAULT 'reference',
  label TEXT NULL,
  source_url TEXT NULL,
  source_anchor_text TEXT NULL,
  weakened INTEGER NOT NULL DEFAULT 0,
  broken INTEGER NOT NULL DEFAULT 0,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_desktop_edges_workspace ON desktop_edges(workspace_id);
CREATE INDEX IF NOT EXISTS idx_desktop_edges_from ON desktop_edges(from_node_id);
CREATE INDEX IF NOT EXISTS idx_desktop_edges_to ON desktop_edges(to_node_id);

CREATE TABLE IF NOT EXISTS desktop_node_legacy_map (
  workspace_id TEXT NOT NULL,
  legacy_kind TEXT NOT NULL,
  legacy_id TEXT NOT NULL,
  node_id TEXT NOT NULL,
  migrated_at_ms INTEGER NOT NULL,
  PRIMARY KEY (workspace_id, legacy_kind, legacy_id)
);

CREATE INDEX IF NOT EXISTS idx_desktop_node_legacy_map_node_id
ON desktop_node_legacy_map(node_id);

INSERT INTO desktop_nodes (
  node_id, workspace_id, node_type, state, title, url, note, color,
  resume_state, last_scroll, offline_artifacts, parent_node_id,
  x, y, w, h, z_index, is_focused, source_tab_id, created_at_ms, updated_at_ms
)
SELECT
  p.pane_id,
  p.workspace_id,
  'pane',
  'open',
  NULLIF(t.title_last, ''),
  NULLIF(t.url_last, ''),
  NULLIF(p.note, ''),
  NULLIF(t.color, ''),
  NULLIF(t.resume_state, ''),
  t.last_scroll,
  t.offline_artifacts,
  NULL,
  p.x,
  p.y,
  p.w,
  p.h,
  p.z_index,
  p.is_focused,
  p.tab_id,
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM panes p
LEFT JOIN tabs t ON t.tab_id = p.tab_id
WHERE NOT EXISTS (
  SELECT 1 FROM desktop_nodes dn WHERE dn.node_id = p.pane_id
);

INSERT INTO desktop_nodes (
  node_id, workspace_id, node_type, state, title, url, note, color,
  resume_state, last_scroll, offline_artifacts, parent_node_id,
  x, y, w, h, z_index, is_focused, source_tab_id, created_at_ms, updated_at_ms
)
SELECT
  'tab_' || t.tab_id,
  t.workspace_id,
  'pane',
  'closed',
  NULLIF(t.title_last, ''),
  NULLIF(t.url_last, ''),
  NULL,
  NULLIF(t.color, ''),
  NULLIF(t.resume_state, ''),
  t.last_scroll,
  t.offline_artifacts,
  NULL,
  120.0 + (CAST(t.position AS REAL) * 36.0),
  120.0 + (CAST(t.position AS REAL) * 24.0),
  960.0,
  640.0,
  t.position,
  0,
  t.tab_id,
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM tabs t
WHERE NOT EXISTS (
  SELECT 1 FROM panes p WHERE p.tab_id = t.tab_id
)
AND NOT EXISTS (
  SELECT 1 FROM desktop_nodes dn WHERE dn.source_tab_id = t.tab_id
);

INSERT OR IGNORE INTO desktop_node_legacy_map (
  workspace_id, legacy_kind, legacy_id, node_id, migrated_at_ms
)
SELECT
  p.workspace_id,
  'pane',
  p.pane_id,
  p.pane_id,
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM panes p;

INSERT OR IGNORE INTO desktop_node_legacy_map (
  workspace_id, legacy_kind, legacy_id, node_id, migrated_at_ms
)
SELECT
  t.workspace_id,
  'tab',
  t.tab_id,
  COALESCE(
    (
      SELECT p.pane_id
      FROM panes p
      WHERE p.tab_id = t.tab_id
      ORDER BY p.z_index ASC, p.pane_id ASC
      LIMIT 1
    ),
    'tab_' || t.tab_id
  ),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM tabs t;
)sql";

    const char kMigration010[] = R"sql(-- 010_env_request_context.sql
CREATE TABLE IF NOT EXISTS environments (
  env_id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  is_default INTEGER NOT NULL DEFAULT 0,
  metadata TEXT NULL,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_environments_default ON environments(is_default);

CREATE TABLE IF NOT EXISTS pane_env_bindings (
  pane_id TEXT PRIMARY KEY,
  env_id TEXT NOT NULL,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_pane_env_bindings_env ON pane_env_bindings(env_id);

INSERT OR IGNORE INTO environments (
  env_id, name, is_default, metadata, created_at_ms, updated_at_ms
)
VALUES (
  'env_default',
  'Default',
  1,
  NULL,
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
);

UPDATE environments
SET is_default = CASE WHEN env_id = 'env_default' THEN 1 ELSE is_default END
WHERE NOT EXISTS (
  SELECT 1 FROM environments e WHERE e.is_default = 1
);

INSERT OR IGNORE INTO pane_env_bindings (
  pane_id, env_id, created_at_ms, updated_at_ms
)
SELECT
  p.pane_id,
  'env_default',
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM panes p;

INSERT OR IGNORE INTO pane_env_bindings (
  pane_id, env_id, created_at_ms, updated_at_ms
)
SELECT
  dn.node_id,
  'env_default',
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER),
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM desktop_nodes dn
WHERE dn.node_type = 'pane';
)sql";

    const char kMigration011[] = R"sql(-- 011_quick_resume_pane_snapshot.sql
ALTER TABLE desktop_nodes ADD COLUMN quick_resume_enabled INTEGER NOT NULL DEFAULT 0;
)sql";

    const char kMigration012[] = R"sql(-- 012_drop_legacy_tab_pane_tables.sql
DROP INDEX IF EXISTS idx_panes_workspace_id;
DROP INDEX IF EXISTS idx_panes_tab_id;
DROP INDEX IF EXISTS idx_panes_workspace_z;
DROP INDEX IF EXISTS idx_tabs_workspace_id;
DROP INDEX IF EXISTS idx_tabs_workspace_position;
DROP TABLE IF EXISTS panes;
DROP TABLE IF EXISTS tabs;
)sql";

    const MigrationDef kMigrations[] = {
        {1, "001_init", kMigration001},
        {2, "002_indexes", kMigration002},
        {3, "003_log_indexer", kMigration003},
        {4, "004_blocks_position", kMigration004},
        {5, "005_guardrails", kMigration005},
        {6, "006_log_indexer_backfill", kMigration006},
        {7, "007_workbench", kMigration007},
        {8, "008_pane_note", kMigration008},
        {9, "009_unified_nodes", kMigration009},
        {10, "010_env_request_context", kMigration010},
        {11, "011_quick_resume_pane_snapshot", kMigration011},
        {12, "012_drop_legacy_tab_pane_tables", kMigration012},
    };

    bool ExecSql(sqlite3 *db, const std::string &sql, std::string *error)
    {
      char *err_msg = nullptr;
      const int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err_msg);
      if (rc != SQLITE_OK)
      {
        if (error)
        {
          if (err_msg)
          {
            *error = err_msg;
          }
          else if (db)
          {
            *error = sqlite3_errmsg(db);
          }
          else
          {
            *error = "sqlite exec failed";
          }
        }
        sqlite3_free(err_msg);
        return false;
      }
      return true;
    }

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string TimestampForFilename()
    {
      const auto now = std::chrono::system_clock::now();
      const auto now_t = std::chrono::system_clock::to_time_t(now);
      std::tm tm{};
    #if defined(_WIN32)
      gmtime_s(&tm, &now_t);
    #else
      gmtime_r(&now_t, &tm);
    #endif
      char buf[32];
      std::snprintf(buf, sizeof(buf), "%04d%02d%02dT%02d%02d%02dZ",
                    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                    tm.tm_hour, tm.tm_min, tm.tm_sec);
      return std::string(buf);
    }

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t c : u8)
      {
        out.push_back(static_cast<char>(c));
      }
      return out;
    }

    bool IsCorruptionCode(int code)
    {
      return code == SQLITE_CORRUPT || code == SQLITE_NOTADB;
    }

  } // namespace

  std::filesystem::path GetDefaultWorkspaceDbPath()
  {
    return util::GetAppDataDir() / "workspace" / "integritellent.db";
  }

  int GetLatestSchemaVersion()
  {
    const int count = static_cast<int>(sizeof(kMigrations) / sizeof(kMigrations[0]));
    return count > 0 ? kMigrations[count - 1].version : 0;
  }

  StoreDb::StoreDb(StoreDbConfig config) : config_(std::move(config))
  {
    if (config_.db_path.empty())
    {
      config_.db_path = GetDefaultWorkspaceDbPath();
    }
  }

  StoreDb::~StoreDb() { Close(); }

  StoreDbOpenResult StoreDb::Open()
  {
    StoreDbOpenResult result;
    Close();

    if (config_.db_path.empty())
    {
      result.error = "workspace db path is empty";
      return result;
    }

    try
    {
      util::EnsureDir(config_.db_path.parent_path());
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }

    const std::string path_utf8 = PathToUtf8(config_.db_path);
    const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    int rc = sqlite3_open_v2(path_utf8.c_str(), &db_, flags, nullptr);
    if (rc != SQLITE_OK)
    {
      if (db_)
      {
        result.error = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        db_ = nullptr;
      }
      else
      {
        result.error = "sqlite open failed";
      }
      return result;
    }

    sqlite3_extended_result_codes(db_, 1);

    std::string err;
    if (!InitPragmas(&err) || !BootstrapMetaTables(&err) || !RunMigrations(&err))
    {
      const int err_code = sqlite3_extended_errcode(db_);
      if (IsCorruptionCode(err_code))
      {
        spdlog::warn("Workspace DB corruption detected ({}). Backing up and recreating.", err);
        Close();
        std::string backup_err;
        if (!BackupCorruptDb(&backup_err))
        {
          result.error = backup_err;
          return result;
        }
        rc = sqlite3_open_v2(path_utf8.c_str(), &db_, flags, nullptr);
        if (rc != SQLITE_OK)
        {
          if (db_)
          {
            result.error = sqlite3_errmsg(db_);
            sqlite3_close(db_);
            db_ = nullptr;
          }
          else
          {
            result.error = "sqlite open failed";
          }
          return result;
        }
        sqlite3_extended_result_codes(db_, 1);
        err.clear();
        if (!InitPragmas(&err) || !BootstrapMetaTables(&err) || !RunMigrations(&err))
        {
          result.error = err;
          Close();
          return result;
        }
        result.ok = true;
        result.recovered_from_corruption = true;
        return result;
      }
      result.error = err;
      Close();
      return result;
    }

    result.ok = true;
    return result;
  }

  void StoreDb::Close()
  {
    if (!db_)
    {
      return;
    }
    sqlite3_close(db_);
    db_ = nullptr;
  }

  bool StoreDb::BootstrapMetaTables(std::string *error)
  {
    if (!db_)
    {
      if (error)
        *error = "db not open";
      return false;
    }
    const char *bootstrap_sql = R"sql(
CREATE TABLE IF NOT EXISTS schema_version (
  version INTEGER PRIMARY KEY,
  applied_at INTEGER NOT NULL
);
)sql";
    return ExecSql(db_, bootstrap_sql, error);
  }

  bool StoreDb::InitPragmas(std::string *error)
  {
    if (!db_)
    {
      if (error)
        *error = "db not open";
      return false;
    }
    if (sqlite3_busy_timeout(db_, config_.busy_timeout_ms) != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      return false;
    }
    if (!ExecSql(db_, "PRAGMA journal_mode=WAL;", error))
    {
      return false;
    }
    if (!ExecSql(db_, "PRAGMA foreign_keys=ON;", error))
    {
      return false;
    }
    return true;
  }

  bool StoreDb::RunMigrations(std::string *error)
  {
    if (!db_)
    {
      if (error)
        *error = "db not open";
      return false;
    }
    const int current = CurrentSchemaVersion(error);
    if (current < 0)
    {
      return false;
    }
    for (const auto &migration : kMigrations)
    {
      if (migration.version <= current)
      {
        continue;
      }
      spdlog::info("Workspace DB migration {} ({})", migration.version, migration.name);
      if (!ApplyMigration(migration.version, migration.name, migration.sql, error))
      {
        return false;
      }
    }
    return true;
  }

  bool StoreDb::ApplyMigration(int version, const char *name, const std::string &sql,
                               std::string *error)
  {
    (void)name;
    if (!ExecSql(db_, "BEGIN IMMEDIATE;", error))
    {
      return false;
    }
    bool already_applied = false;
    if (!HasSchemaVersion(version, &already_applied, error))
    {
      ExecSql(db_, "ROLLBACK;", nullptr);
      return false;
    }
    if (already_applied)
    {
      if (!ExecSql(db_, "COMMIT;", error))
      {
        ExecSql(db_, "ROLLBACK;", nullptr);
        return false;
      }
      spdlog::info("Workspace DB migration {} already applied by another process", version);
      return true;
    }
    if (!ExecSql(db_, sql, error))
    {
      ExecSql(db_, "ROLLBACK;", nullptr);
      return false;
    }
    if (!InsertSchemaVersion(version, error))
    {
      ExecSql(db_, "ROLLBACK;", nullptr);
      return false;
    }
    if (!ExecSql(db_, "COMMIT;", error))
    {
      ExecSql(db_, "ROLLBACK;", nullptr);
      return false;
    }
    spdlog::info("Workspace DB migration {} applied", version);
    return true;
  }

  bool StoreDb::HasSchemaVersion(int version, bool *out, std::string *error) const
  {
    if (!out)
    {
      if (error)
      {
        *error = "out is null";
      }
      return false;
    }
    const char *sql = "SELECT 1 FROM schema_version WHERE version=? LIMIT 1";
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
      {
        *error = sqlite3_errmsg(db_);
      }
      return false;
    }
    sqlite3_bind_int(stmt, 1, version);
    rc = sqlite3_step(stmt);
    *out = (rc == SQLITE_ROW);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE)
    {
      if (error)
      {
        *error = sqlite3_errmsg(db_);
      }
      sqlite3_finalize(stmt);
      return false;
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool StoreDb::InsertSchemaVersion(int version, std::string *error)
  {
    const char *sql = "INSERT INTO schema_version (version, applied_at) VALUES (?, ?)";
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      return false;
    }
    sqlite3_bind_int(stmt, 1, version);
    sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(NowUnixMs()));
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      return false;
    }
    return true;
  }

  int StoreDb::CurrentSchemaVersion(std::string *error) const
  {
    const char *check_sql =
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='schema_version'";
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v2(db_, check_sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      return -1;
    }
    rc = sqlite3_step(stmt);
    const bool has_table = (rc == SQLITE_ROW);
    sqlite3_finalize(stmt);
    if (!has_table)
    {
      return 0;
    }

    const char *sql = "SELECT MAX(version) FROM schema_version";
    rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      return -1;
    }
    rc = sqlite3_step(stmt);
    int version = 0;
    if (rc == SQLITE_ROW)
    {
      if (sqlite3_column_type(stmt, 0) != SQLITE_NULL)
      {
        version = sqlite3_column_int(stmt, 0);
      }
    }
    else if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db_);
      sqlite3_finalize(stmt);
      return -1;
    }
    sqlite3_finalize(stmt);
    return version;
  }

  bool StoreDb::BackupCorruptDb(std::string *error)
  {
    std::error_code ec;
    if (!std::filesystem::exists(config_.db_path, ec) || ec)
    {
      return true;
    }
    auto backup_path = config_.db_path;
    backup_path += ".corrupt_" + TimestampForFilename();
    std::filesystem::rename(config_.db_path, backup_path, ec);
    if (ec)
    {
      if (error)
        *error = "failed to backup workspace db: " + ec.message();
      return false;
    }
    spdlog::warn("Workspace DB backed up to {}", backup_path.string());
    return true;
  }

} // namespace aw::store
