#include "store/store_api.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <unordered_map>
#include <unordered_set>

#include <windows.h>
#include <bcrypt.h>

#include "nlohmann/json.hpp"
#include "sqlite3.h"
#include "store/store_db.h"
#include "util/json_canon.h"

namespace aw::store
{
  namespace
  {

    constexpr size_t kMaxValueJsonBytes = 64 * 1024;
    std::atomic<uint64_t> g_savepoint_id{1};

    struct ScopedStmt
    {
      sqlite3_stmt *stmt = nullptr;
      ~ScopedStmt()
      {
        if (stmt)
        {
          sqlite3_finalize(stmt);
        }
      }
    };

    bool Prepare(sqlite3 *db, const char *sql, sqlite3_stmt **stmt, std::string *error);

    bool Exec(sqlite3 *db, const char *sql, std::string *error)
    {
      char *err_msg = nullptr;
      const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err_msg);
      if (rc != SQLITE_OK)
      {
        if (error)
        {
          if (err_msg)
          {
            *error = err_msg;
          }
          else
          {
            *error = sqlite3_errmsg(db);
          }
        }
        sqlite3_free(err_msg);
        return false;
      }
      return true;
    }

    bool HasTable(sqlite3 *db, const char *name, std::string *error)
    {
      if (!db || !name)
      {
        if (error)
          *error = "db or name is null";
        return false;
      }
      const char *sql =
          "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?1 LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, name, -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
        return true;
      if (rc == SQLITE_DONE)
        return false;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    bool EnsureLogIndexerTables(sqlite3 *db, std::string *error)
    {
      // Keep in sync with migrations 003_log_indexer + 006_log_indexer_backfill.
      // We intentionally do this lazily so template DBs can remain minimal until the
      // indexer (or log event queries) are actually used.
      if (!db)
      {
        if (error)
          *error = "db is null";
        return false;
      }

      std::string local_err;
      const bool has_state = HasTable(db, "log_index_state", &local_err);
      if (!local_err.empty())
      {
        if (error)
          *error = local_err;
        return false;
      }
      local_err.clear();
      const bool has_index = HasTable(db, "log_event_index", &local_err);
      if (!local_err.empty())
      {
        if (error)
          *error = local_err;
        return false;
      }
      if (has_state && has_index)
      {
        return true;
      }

      const char *sql = R"sql(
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
      return Exec(db, sql, error);
    }

    class Transaction
    {
    public:
      Transaction(sqlite3 *db, std::string *error) : db_(db)
      {
        if (!db_)
        {
          if (error)
            *error = "db is null";
          return;
        }
        if (sqlite3_get_autocommit(db_) == 0)
        {
          nested_ = true;
          savepoint_name_ = "sp_" + std::to_string(g_savepoint_id.fetch_add(1));
          const std::string sql = "SAVEPOINT " + savepoint_name_;
          ok_ = Exec(db_, sql.c_str(), error);
        }
        else
        {
          ok_ = Exec(db_, "BEGIN IMMEDIATE;", error);
        }
      }
      ~Transaction()
      {
        if (ok_ && !committed_)
        {
          if (nested_)
          {
            const std::string rollback_sql = "ROLLBACK TO " + savepoint_name_;
            Exec(db_, rollback_sql.c_str(), nullptr);
            const std::string release_sql = "RELEASE " + savepoint_name_;
            Exec(db_, release_sql.c_str(), nullptr);
          }
          else
          {
            Exec(db_, "ROLLBACK;", nullptr);
          }
        }
      }
      bool ok() const { return ok_; }
      bool Commit(std::string *error)
      {
        if (!ok_)
        {
          return false;
        }
        if (nested_)
        {
          const std::string sql = "RELEASE " + savepoint_name_;
          committed_ = Exec(db_, sql.c_str(), error);
        }
        else
        {
          committed_ = Exec(db_, "COMMIT;", error);
        }
        return committed_;
      }

    private:
      sqlite3 *db_ = nullptr;
      bool ok_ = false;
      bool committed_ = false;
      bool nested_ = false;
      std::string savepoint_name_;
    };

    sqlite3 *DbOrError(StoreDb *db, std::string *error)
    {
      if (!db || !db->db())
      {
        if (error)
        {
          *error = "workspace db is not open";
        }
        return nullptr;
      }
      return db->db();
    }

    bool Prepare(sqlite3 *db, const char *sql, sqlite3_stmt **stmt, std::string *error)
    {
      const int rc = sqlite3_prepare_v2(db, sql, -1, stmt, nullptr);
      if (rc != SQLITE_OK)
      {
        if (error)
        {
          *error = sqlite3_errmsg(db);
        }
        return false;
      }
      return true;
    }

    bool StepDone(sqlite3 *db, sqlite3_stmt *stmt, std::string *error)
    {
      const int rc = sqlite3_step(stmt);
      if (rc != SQLITE_DONE)
      {
        if (error)
        {
          *error = sqlite3_errmsg(db);
        }
        return false;
      }
      return true;
    }

    std::optional<std::string> ColumnTextOptional(sqlite3_stmt *stmt, int col)
    {
      if (sqlite3_column_type(stmt, col) == SQLITE_NULL)
      {
        return std::nullopt;
      }
      const unsigned char *text = sqlite3_column_text(stmt, col);
      if (!text)
      {
        return std::string();
      }
      return std::string(reinterpret_cast<const char *>(text));
    }

    std::optional<int64_t> ColumnInt64Optional(sqlite3_stmt *stmt, int col)
    {
      if (sqlite3_column_type(stmt, col) == SQLITE_NULL)
      {
        return std::nullopt;
      }
      return static_cast<int64_t>(sqlite3_column_int64(stmt, col));
    }

    std::string ColumnText(sqlite3_stmt *stmt, int col)
    {
      const unsigned char *text = sqlite3_column_text(stmt, col);
      if (!text)
      {
        return std::string();
      }
      return std::string(reinterpret_cast<const char *>(text));
    }

    int64_t ColumnInt64(sqlite3_stmt *stmt, int col)
    {
      if (sqlite3_column_type(stmt, col) == SQLITE_NULL)
      {
        return 0;
      }
      return static_cast<int64_t>(sqlite3_column_int64(stmt, col));
    }

    double ColumnDouble(sqlite3_stmt *stmt, int col)
    {
      if (sqlite3_column_type(stmt, col) == SQLITE_NULL)
      {
        return 0.0;
      }
      return sqlite3_column_double(stmt, col);
    }

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string BytesToUuid(const unsigned char *bytes)
    {
      static constexpr char kHex[] = "0123456789abcdef";
      std::string out;
      out.reserve(36);
      for (int i = 0; i < 16; i++)
      {
        if (i == 4 || i == 6 || i == 8 || i == 10)
        {
          out.push_back('-');
        }
        const unsigned char byte = bytes[i];
        out.push_back(kHex[(byte >> 4) & 0xF]);
        out.push_back(kHex[byte & 0xF]);
      }
      return out;
    }

    std::string NewBlockId()
    {
      static std::atomic<uint64_t> counter{1};
      const auto now_ms = static_cast<uint64_t>(NowUnixMs());
      const auto seq = counter.fetch_add(1);
      return "blk_" + std::to_string(now_ms) + "_" + std::to_string(seq);
    }

    std::string NewUuidV4()
    {
      unsigned char bytes[16] = {};
      const NTSTATUS status =
          BCryptGenRandom(nullptr, bytes, static_cast<ULONG>(sizeof(bytes)),
                          BCRYPT_USE_SYSTEM_PREFERRED_RNG);
      if (status != 0)
      {
        static std::atomic<uint64_t> counter{1};
        return "uuid_" + std::to_string(NowUnixMs()) + "_" +
               std::to_string(counter.fetch_add(1));
      }
      bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0F) | 0x40);
      bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3F) | 0x80);
      return BytesToUuid(bytes);
    }

    bool CanonicalizeJsonString(const std::string &input, std::string *output,
                                std::string *error)
    {
      try
      {
        const auto parsed = aw::util::ParseJsonStrict(input);
        *output = aw::util::DumpCanonical(parsed);
        return true;
      }
      catch (const std::exception &e)
      {
        if (error)
        {
          *error = e.what();
        }
        return false;
      }
    }

    bool ValidateValueSize(const std::string &value_json, std::string *error)
    {
      if (value_json.size() > kMaxValueJsonBytes)
      {
        if (error)
        {
          *error = "value_json exceeds 64KB cap";
        }
        return false;
      }
      return true;
    }

    bool BlockExists(sqlite3 *db, const std::string &block_id, std::string *error)
    {
      const char *sql = "SELECT 1 FROM blocks WHERE id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool WorkspaceExists(sqlite3 *db, const std::string &workspace_id,
                         std::string *error)
    {
      const char *sql = "SELECT 1 FROM workspaces WHERE workspace_id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool TabExists(sqlite3 *db, const std::string &tab_id, std::string *error)
    {
      const char *sql =
          "SELECT 1 FROM desktop_nodes "
          "WHERE node_type='pane' AND (source_tab_id=? OR node_id=?) LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool PaneExists(sqlite3 *db, const std::string &pane_id, std::string *error)
    {
      const char *sql =
          "SELECT 1 FROM desktop_nodes WHERE node_type='pane' AND node_id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, pane_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool DesktopNodeExists(sqlite3 *db, const std::string &node_id, std::string *error)
    {
      const char *sql = "SELECT 1 FROM desktop_nodes WHERE node_id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool EnvironmentExists(sqlite3 *db, const std::string &env_id, std::string *error)
    {
      const char *sql = "SELECT 1 FROM environments WHERE env_id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, env_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        return false;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool NextTabPosition(sqlite3 *db, const std::string &workspace_id,
                         int64_t *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "out is null";
        return false;
      }
      const char *sql =
          "SELECT COALESCE(MAX(z_index), -1) + 1 "
          "FROM desktop_nodes WHERE workspace_id=? AND node_type='pane'";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out = ColumnInt64(stmt.stmt, 0);
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        *out = 0;
        return true;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    bool NextPaneZIndex(sqlite3 *db, const std::string &workspace_id,
                        int64_t *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "out is null";
        return false;
      }
      const char *sql =
          "SELECT COALESCE(MAX(z_index), -1) + 1 "
          "FROM desktop_nodes WHERE workspace_id=? AND node_type='pane'";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out = ColumnInt64(stmt.stmt, 0);
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        *out = 0;
        return true;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    bool NextDesktopNodeZIndex(sqlite3 *db, const std::string &workspace_id,
                               int64_t *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "out is null";
        return false;
      }
      const char *sql =
          "SELECT COALESCE(MAX(z_index), -1) + 1 FROM desktop_nodes WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out = ColumnInt64(stmt.stmt, 0);
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        *out = 0;
        return true;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool NextFolderItemOrder(sqlite3 *db, const std::string &folder_id,
                             int64_t *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "out is null";
        return false;
      }
      const char *sql =
          "SELECT COALESCE(MAX(item_order), -1) + 1 FROM folder_items WHERE folder_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, folder_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out = ColumnInt64(stmt.stmt, 0);
        return true;
      }
      if (rc == SQLITE_DONE)
      {
        *out = 0;
        return true;
      }
      if (error)
      {
        *error = sqlite3_errmsg(db);
      }
      return false;
    }

    bool UpsertLegacyNodeMapping(sqlite3 *db,
                                 const std::string &workspace_id,
                                 const std::string &legacy_kind,
                                 const std::string &legacy_id,
                                 const std::string &node_id,
                                 std::string *error)
    {
      if (!db)
      {
        if (error)
        {
          *error = "db is null";
        }
        return false;
      }
      if (workspace_id.empty() || legacy_kind.empty() || legacy_id.empty() || node_id.empty())
      {
        if (error)
        {
          *error = "workspace_id/legacy_kind/legacy_id/node_id are required";
        }
        return false;
      }
      const char *sql =
          "INSERT INTO desktop_node_legacy_map (workspace_id, legacy_kind, legacy_id, "
          "node_id, migrated_at_ms) VALUES (?, ?, ?, ?, ?) "
          "ON CONFLICT(workspace_id, legacy_kind, legacy_id) DO UPDATE SET "
          "node_id=excluded.node_id, migrated_at_ms=excluded.migrated_at_ms";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      const int64_t now_ms = NowUnixMs();
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, legacy_kind.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 3, legacy_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 4, node_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(now_ms));
      return StepDone(db, stmt.stmt, error);
    }

    bool BackfillDesktopNodesFromLegacy(sqlite3 *db, const std::string &workspace_id,
                                        std::string *error)
    {
      if (!db)
      {
        if (error)
          *error = "db is null";
        return false;
      }
      if (workspace_id.empty())
      {
        return true;
      }
      std::string has_table_err;
      const bool has_tabs = HasTable(db, "tabs", &has_table_err);
      if (!has_table_err.empty())
      {
        if (error)
        {
          *error = has_table_err;
        }
        return false;
      }
      has_table_err.clear();
      const bool has_panes = HasTable(db, "panes", &has_table_err);
      if (!has_table_err.empty())
      {
        if (error)
        {
          *error = has_table_err;
        }
        return false;
      }
      // Legacy tables were removed after v1 migration cleanup; nothing to backfill.
      if (!has_tabs || !has_panes)
      {
        return true;
      }

      Transaction txn(db, error);
      if (!txn.ok())
      {
        return false;
      }

      {
        const char *sql = R"sql(
INSERT INTO desktop_nodes (
  node_id, workspace_id, node_type, state, title, url, note, color,
  quick_resume_enabled, resume_state, last_scroll, offline_artifacts, parent_node_id,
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
  0,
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
WHERE p.workspace_id = ?1
  AND NOT EXISTS (
    SELECT 1 FROM desktop_nodes dn WHERE dn.node_id = p.pane_id
  );
)sql";
        ScopedStmt stmt;
        if (!Prepare(db, sql, &stmt.stmt, error))
        {
          return false;
        }
        sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }

      {
        const char *sql = R"sql(
INSERT INTO desktop_nodes (
  node_id, workspace_id, node_type, state, title, url, note, color,
  quick_resume_enabled, resume_state, last_scroll, offline_artifacts, parent_node_id,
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
  0,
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
WHERE t.workspace_id = ?1
  AND NOT EXISTS (SELECT 1 FROM panes p WHERE p.tab_id = t.tab_id)
  AND NOT EXISTS (SELECT 1 FROM desktop_nodes dn WHERE dn.source_tab_id = t.tab_id);
)sql";
        ScopedStmt stmt;
        if (!Prepare(db, sql, &stmt.stmt, error))
        {
          return false;
        }
        sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }

      {
        const char *sql = R"sql(
INSERT OR IGNORE INTO desktop_node_legacy_map (
  workspace_id, legacy_kind, legacy_id, node_id, migrated_at_ms
)
SELECT
  p.workspace_id,
  'pane',
  p.pane_id,
  p.pane_id,
  CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER)
FROM panes p
WHERE p.workspace_id = ?1;
)sql";
        ScopedStmt stmt;
        if (!Prepare(db, sql, &stmt.stmt, error))
        {
          return false;
        }
        sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }

      {
        const char *sql = R"sql(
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
FROM tabs t
WHERE t.workspace_id = ?1;
)sql";
        ScopedStmt stmt;
        if (!Prepare(db, sql, &stmt.stmt, error))
        {
          return false;
        }
        sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }

      return txn.Commit(error);
    }

    bool BindOptionalText(sqlite3_stmt *stmt, int index,
                          const std::optional<std::string> &value)
    {
      if (!value)
      {
        return sqlite3_bind_null(stmt, index) == SQLITE_OK;
      }
      return sqlite3_bind_text(stmt, index, value->c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK;
    }

    bool BindOptionalInt64(sqlite3_stmt *stmt, int index,
                           const std::optional<int64_t> &value)
    {
      if (!value)
      {
        return sqlite3_bind_null(stmt, index) == SQLITE_OK;
      }
      return sqlite3_bind_int64(stmt, index,
                                static_cast<sqlite3_int64>(*value)) == SQLITE_OK;
    }

    struct SchemaSpec
    {
      std::string schema_id;
      std::string block_type;
      std::map<std::string, std::string> property_types;
    };

    struct ViewFilterSpec
    {
      std::string op;
      std::string key;
      nlohmann::json value;
    };

    struct ViewSortSpec
    {
      std::string key;
      std::string dir;
    };

    struct ViewSpec
    {
      std::string view_id;
      std::string schema_id;
      std::string type;
      std::vector<std::string> columns;
      std::vector<ViewFilterSpec> filters;
      std::optional<ViewSortSpec> sort;
      int page_size = 50;
    };

    bool ParseSchemaSpec(const std::string &schema_json, SchemaSpec *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "schema spec output is null";
        return false;
      }
      out->schema_id.clear();
      out->block_type.clear();
      out->property_types.clear();
      nlohmann::json parsed;
      try
      {
        parsed = aw::util::ParseJsonStrict(schema_json);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
      if (!parsed.is_object())
      {
        if (error)
          *error = "schema_json must be an object";
        return false;
      }
      if (parsed.contains("schema_id") && parsed.at("schema_id").is_string())
      {
        out->schema_id = parsed.at("schema_id").get<std::string>();
      }
      if (parsed.contains("block_type") && parsed.at("block_type").is_string())
      {
        out->block_type = parsed.at("block_type").get<std::string>();
      }
      if (out->block_type.empty())
      {
        if (error)
          *error = "schema_json missing block_type";
        return false;
      }
      if (parsed.contains("properties") && parsed.at("properties").is_object())
      {
        for (const auto &item : parsed.at("properties").items())
        {
          if (!item.value().is_object())
          {
            continue;
          }
          if (!item.value().contains("type") || !item.value().at("type").is_string())
          {
            continue;
          }
          out->property_types[item.key()] = item.value().at("type").get<std::string>();
        }
      }
      return true;
    }

    bool ParseViewSpec(const std::string &view_json, ViewSpec *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "view spec output is null";
        return false;
      }
      out->view_id.clear();
      out->schema_id.clear();
      out->type.clear();
      out->columns.clear();
      out->filters.clear();
      out->sort.reset();
      out->page_size = 50;
      nlohmann::json parsed;
      try
      {
        parsed = aw::util::ParseJsonStrict(view_json);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
      if (!parsed.is_object())
      {
        if (error)
          *error = "view_json must be an object";
        return false;
      }
      if (parsed.contains("view_id") && parsed.at("view_id").is_string())
      {
        out->view_id = parsed.at("view_id").get<std::string>();
      }
      if (parsed.contains("schema_id") && parsed.at("schema_id").is_string())
      {
        out->schema_id = parsed.at("schema_id").get<std::string>();
      }
      if (parsed.contains("type") && parsed.at("type").is_string())
      {
        out->type = parsed.at("type").get<std::string>();
      }
      if (!out->type.empty() && out->type != "table")
      {
        if (error)
          *error = "view_json type must be 'table'";
        return false;
      }
      if (!parsed.contains("columns") || !parsed.at("columns").is_array())
      {
        if (error)
          *error = "view_json columns must be an array";
        return false;
      }
      for (const auto &col : parsed.at("columns"))
      {
        if (!col.is_string())
        {
          if (error)
            *error = "view_json columns must be strings";
          return false;
        }
        out->columns.push_back(col.get<std::string>());
      }
      if (parsed.contains("filters"))
      {
        if (!parsed.at("filters").is_array())
        {
          if (error)
            *error = "view_json filters must be an array";
          return false;
        }
        for (const auto &filter : parsed.at("filters"))
        {
          if (!filter.is_object())
          {
            if (error)
              *error = "view_json filter must be an object";
            return false;
          }
          if (!filter.contains("op") || !filter.at("op").is_string())
          {
            if (error)
              *error = "view_json filter missing op";
            return false;
          }
          if (!filter.contains("key") || !filter.at("key").is_string())
          {
            if (error)
              *error = "view_json filter missing key";
            return false;
          }
          ViewFilterSpec spec;
          spec.op = filter.at("op").get<std::string>();
          spec.key = filter.at("key").get<std::string>();
          if (filter.contains("value"))
          {
            spec.value = filter.at("value");
          }
          else
          {
            spec.value = nullptr;
          }
          out->filters.push_back(std::move(spec));
        }
      }
      if (parsed.contains("sort") && !parsed.at("sort").is_null())
      {
        if (!parsed.at("sort").is_object())
        {
          if (error)
            *error = "view_json sort must be an object";
          return false;
        }
        const auto &sort = parsed.at("sort");
        if (!sort.contains("key") || !sort.at("key").is_string())
        {
          if (error)
            *error = "view_json sort missing key";
          return false;
        }
        ViewSortSpec spec;
        spec.key = sort.at("key").get<std::string>();
        if (sort.contains("dir") && sort.at("dir").is_string())
        {
          spec.dir = sort.at("dir").get<std::string>();
        }
        else
        {
          spec.dir = "desc";
        }
        out->sort = std::move(spec);
      }
      if (parsed.contains("page_size"))
      {
        const auto &page_size = parsed.at("page_size");
        if (page_size.is_number_integer())
        {
          out->page_size = page_size.get<int>();
        }
      }
      return true;
    }

    std::string EscapeLikePattern(const std::string &value)
    {
      std::string out;
      out.reserve(value.size());
      for (const char c : value)
      {
        if (c == '%' || c == '_' || c == '\\')
        {
          out.push_back('\\');
        }
        out.push_back(c);
      }
      return out;
    }

    struct ChildEntry
    {
      std::string id;
      int64_t position = 0;
      int64_t created_at_ms = 0;
    };

    bool LoadChildEntries(sqlite3 *db, const std::string &parent_id,
                          std::vector<ChildEntry> *out, std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "out is null";
        return false;
      }
      out->clear();
      const char *sql =
          "SELECT id, position, created_at FROM blocks WHERE parent_id=? "
          "ORDER BY position ASC, created_at ASC, id ASC";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, parent_id.c_str(), -1, SQLITE_TRANSIENT);
      while (true)
      {
        const int rc = sqlite3_step(stmt.stmt);
        if (rc == SQLITE_ROW)
        {
          ChildEntry entry;
          entry.id = ColumnText(stmt.stmt, 0);
          entry.position = ColumnInt64(stmt.stmt, 1);
          entry.created_at_ms = ColumnInt64(stmt.stmt, 2);
          out->push_back(std::move(entry));
          continue;
        }
        if (rc == SQLITE_DONE)
          break;
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      return true;
    }

    bool NormalizeChildPositions(sqlite3 *db, std::vector<ChildEntry> *entries,
                                 std::string *error)
    {
      if (!entries)
      {
        if (error)
          *error = "entries is null";
        return false;
      }
      const char *sql = "UPDATE blocks SET position=? WHERE id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      int64_t next_pos = 1000;
      for (auto &entry : *entries)
      {
        if (entry.position != next_pos)
        {
          sqlite3_reset(stmt.stmt);
          sqlite3_clear_bindings(stmt.stmt);
          sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(next_pos));
          sqlite3_bind_text(stmt.stmt, 2, entry.id.c_str(), -1, SQLITE_TRANSIENT);
          if (!StepDone(db, stmt.stmt, error))
          {
            return false;
          }
          entry.position = next_pos;
        }
        next_pos += 1000;
      }
      return true;
    }

    int ClampIndex(int index, size_t size)
    {
      if (index < 0)
        return 0;
      if (static_cast<size_t>(index) > size)
        return static_cast<int>(size);
      return index;
    }

    int64_t ComputeInsertPosition(const std::vector<ChildEntry> &entries, int index,
                                  bool *needs_normalize)
    {
      if (needs_normalize)
        *needs_normalize = false;
      if (entries.empty())
      {
        return 1000;
      }
      const int clamped = ClampIndex(index, entries.size());
      if (clamped <= 0)
      {
        if (entries.front().position > 1000)
        {
          return entries.front().position - 1000;
        }
        if (needs_normalize)
          *needs_normalize = true;
        return 0;
      }
      if (static_cast<size_t>(clamped) >= entries.size())
      {
        if (entries.back().position >= 1000)
        {
          return entries.back().position + 1000;
        }
        if (needs_normalize)
          *needs_normalize = true;
        return 0;
      }
      const int64_t prev = entries[static_cast<size_t>(clamped - 1)].position;
      const int64_t next = entries[static_cast<size_t>(clamped)].position;
      if (next - prev > 1)
      {
        return prev + (next - prev) / 2;
      }
      if (needs_normalize)
        *needs_normalize = true;
      return 0;
    }

    int64_t ComputeInsertPositionAfterNormalize(const std::vector<ChildEntry> &entries,
                                                int index)
    {
      if (entries.empty())
      {
        return 1000;
      }
      const int clamped = ClampIndex(index, entries.size());
      if (clamped <= 0)
      {
        return entries.front().position / 2;
      }
      if (static_cast<size_t>(clamped) >= entries.size())
      {
        return entries.back().position + 1000;
      }
      const int64_t prev = entries[static_cast<size_t>(clamped - 1)].position;
      const int64_t next = entries[static_cast<size_t>(clamped)].position;
      return prev + (next - prev) / 2;
    }

  } // namespace

  StoreApi::StoreApi(StoreDb *db) : db_(db) {}

  bool StoreApi::CreateBlock(const std::string &type, const std::optional<std::string> &parent_id,
                             const PropertyMap &props, std::string *out_block_id,
                             std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out_block_id)
    {
      if (error)
        *error = "out_block_id is null";
      return false;
    }

    const auto now_ms = NowUnixMs();
    const std::string block_id = NewBlockId();

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    {
      const char *sql =
          "INSERT INTO blocks (id, type, parent_id, created_at, updated_at) "
          "VALUES (?, ?, ?, ?, ?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, type.c_str(), -1, SQLITE_TRANSIENT);
      if (!BindOptionalText(stmt.stmt, 3, parent_id))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(now_ms));
      sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(now_ms));
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }

    if (!props.empty())
    {
      const char *sql =
          "INSERT INTO properties (block_id, key, value_type, value_json) "
          "VALUES (?, ?, ?, ?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      for (const auto &[key, value] : props)
      {
        std::string canon_json;
        if (!CanonicalizeJsonString(value.value_json, &canon_json, error))
        {
          return false;
        }
        if (!ValidateValueSize(canon_json, error))
        {
          return false;
        }
        sqlite3_reset(stmt.stmt);
        sqlite3_clear_bindings(stmt.stmt);
        sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, value.value_type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 4, canon_json.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }
    }

    if (!txn.Commit(error))
    {
      return false;
    }
    *out_block_id = block_id;
    return true;
  }

  bool StoreApi::CreateChildBlock(const std::string &parent_id, const std::string &type,
                                  const PropertyMap &props, int insert_index,
                                  std::string *out_block_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (parent_id.empty())
    {
      if (error)
        *error = "parent_id is required";
      return false;
    }
    if (type.empty())
    {
      if (error)
        *error = "type is required";
      return false;
    }
    if (!out_block_id)
    {
      if (error)
        *error = "out_block_id is null";
      return false;
    }
    if (!BlockExists(db, parent_id, error))
    {
      if (error && error->empty())
      {
        *error = "parent block not found";
      }
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    std::vector<ChildEntry> siblings;
    if (!LoadChildEntries(db, parent_id, &siblings, error))
    {
      return false;
    }
    bool needs_normalize = false;
    int64_t position = ComputeInsertPosition(siblings, insert_index, &needs_normalize);
    if (needs_normalize)
    {
      if (!NormalizeChildPositions(db, &siblings, error))
      {
        return false;
      }
      position = ComputeInsertPositionAfterNormalize(siblings, insert_index);
    }

    const auto now_ms = NowUnixMs();
    const std::string block_id = NewBlockId();

    {
      const char *sql =
          "INSERT INTO blocks (id, type, parent_id, position, created_at, updated_at) "
          "VALUES (?, ?, ?, ?, ?, ?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, type.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 3, parent_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(position));
      sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(now_ms));
      sqlite3_bind_int64(stmt.stmt, 6, static_cast<sqlite3_int64>(now_ms));
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }

    if (!props.empty())
    {
      const char *sql =
          "INSERT INTO properties (block_id, key, value_type, value_json) "
          "VALUES (?, ?, ?, ?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      for (const auto &[key, value] : props)
      {
        std::string canon_json;
        if (!CanonicalizeJsonString(value.value_json, &canon_json, error))
        {
          return false;
        }
        if (!ValidateValueSize(canon_json, error))
        {
          return false;
        }
        sqlite3_reset(stmt.stmt);
        sqlite3_clear_bindings(stmt.stmt);
        sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, value.value_type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 4, canon_json.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }
    }

    if (!txn.Commit(error))
    {
      return false;
    }
    *out_block_id = block_id;
    return true;
  }

  bool StoreApi::UpsertBlockRow(const BlockRow &block, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    const auto created_at = block.created_at_ms > 0 ? block.created_at_ms : NowUnixMs();
    const auto updated_at = block.updated_at_ms > 0 ? block.updated_at_ms : NowUnixMs();

    const char *sql =
        "INSERT INTO blocks (id, type, parent_id, created_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET "
        "type=excluded.type, parent_id=excluded.parent_id, updated_at=excluded.updated_at";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, block.id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, block.type.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 3, block.parent_id))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(created_at));
    sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(updated_at));
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<BlockWithProperties> StoreApi::GetBlock(const std::string &block_id,
                                                        std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;

    const char *sql =
        "SELECT id, type, parent_id, position, created_at, updated_at FROM blocks WHERE id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }

    BlockWithProperties out;
    out.block.id = ColumnText(stmt.stmt, 0);
    out.block.type = ColumnText(stmt.stmt, 1);
    out.block.parent_id = ColumnTextOptional(stmt.stmt, 2);
    out.block.created_at_ms = ColumnInt64(stmt.stmt, 3);
    out.block.updated_at_ms = ColumnInt64(stmt.stmt, 4);

    PropertyMap props;
    if (!GetProperties(block_id, &props, error))
    {
      return std::nullopt;
    }
    out.properties = std::move(props);
    return out;
  }

  bool StoreApi::UpdateBlock(const std::string &block_id, const PropertyMap &patch_props,
                             int64_t updated_at_ms, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    if (!BlockExists(db, block_id, error))
    {
      if (error && error->empty())
      {
        *error = "block not found";
      }
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    if (!patch_props.empty())
    {
      const char *sql =
          "INSERT INTO properties (block_id, key, value_type, value_json) "
          "VALUES (?, ?, ?, ?) "
          "ON CONFLICT(block_id, key) DO UPDATE SET "
          "value_type=excluded.value_type, value_json=excluded.value_json";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      for (const auto &[key, value] : patch_props)
      {
        std::string canon_json;
        if (!CanonicalizeJsonString(value.value_json, &canon_json, error))
        {
          return false;
        }
        if (!ValidateValueSize(canon_json, error))
        {
          return false;
        }
        sqlite3_reset(stmt.stmt);
        sqlite3_clear_bindings(stmt.stmt);
        sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, value.value_type.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 4, canon_json.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt.stmt, error))
        {
          return false;
        }
      }
    }

    const auto update_ms = (updated_at_ms > 0) ? updated_at_ms : NowUnixMs();
    {
      const char *sql = "UPDATE blocks SET updated_at=? WHERE id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(update_ms));
      sqlite3_bind_text(stmt.stmt, 2, block_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }

    return txn.Commit(error);
  }

  bool StoreApi::UpdateBlockProps(const std::string &block_id,
                                  const PropertyMap &patch_props,
                                  std::string *error)
  {
    const auto now_ms = NowUnixMs();
    return UpdateBlock(block_id, patch_props, now_ms, error);
  }

  bool StoreApi::DeleteBlock(const std::string &block_id, bool cascade_children,
                             std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    if (!BlockExists(db, block_id, error))
    {
      if (error && error->empty())
      {
        *error = "block not found";
      }
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    std::vector<std::string> to_delete;
    to_delete.push_back(block_id);

    if (cascade_children)
    {
      const char *sql = "SELECT id FROM blocks WHERE parent_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      for (size_t i = 0; i < to_delete.size(); i++)
      {
        const auto &parent = to_delete[i];
        sqlite3_reset(stmt.stmt);
        sqlite3_clear_bindings(stmt.stmt);
        sqlite3_bind_text(stmt.stmt, 1, parent.c_str(), -1, SQLITE_TRANSIENT);
        while (true)
        {
          const int rc = sqlite3_step(stmt.stmt);
          if (rc == SQLITE_ROW)
          {
            to_delete.emplace_back(ColumnText(stmt.stmt, 0));
            continue;
          }
          if (rc == SQLITE_DONE)
          {
            break;
          }
          if (error)
          {
            *error = sqlite3_errmsg(db);
          }
          return false;
        }
      }
    }
    else
    {
      const char *sql = "SELECT 1 FROM blocks WHERE parent_id=? LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        if (error)
        {
          *error = "block has children";
        }
        return false;
      }
      if (rc != SQLITE_DONE)
      {
        if (error)
        {
          *error = sqlite3_errmsg(db);
        }
        return false;
      }
    }

    {
      const char *sql_props = "DELETE FROM properties WHERE block_id=?";
      const char *sql_rels = "DELETE FROM relations WHERE from_block_id=? OR to_block_id=?";
      const char *sql_blocks = "DELETE FROM blocks WHERE id=?";
      ScopedStmt stmt_props;
      ScopedStmt stmt_rels;
      ScopedStmt stmt_blocks;
      if (!Prepare(db, sql_props, &stmt_props.stmt, error))
        return false;
      if (!Prepare(db, sql_rels, &stmt_rels.stmt, error))
        return false;
      if (!Prepare(db, sql_blocks, &stmt_blocks.stmt, error))
        return false;

      for (const auto &id : to_delete)
      {
        sqlite3_reset(stmt_props.stmt);
        sqlite3_clear_bindings(stmt_props.stmt);
        sqlite3_bind_text(stmt_props.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt_props.stmt, error))
          return false;

        sqlite3_reset(stmt_rels.stmt);
        sqlite3_clear_bindings(stmt_rels.stmt);
        sqlite3_bind_text(stmt_rels.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt_rels.stmt, 2, id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt_rels.stmt, error))
          return false;

        sqlite3_reset(stmt_blocks.stmt);
        sqlite3_clear_bindings(stmt_blocks.stmt);
        sqlite3_bind_text(stmt_blocks.stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
        if (!StepDone(db, stmt_blocks.stmt, error))
          return false;
      }
    }

    return txn.Commit(error);
  }

  bool StoreApi::ListChildren(const std::string &parent_id, std::vector<BlockRow> *out,
                              std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT id, type, parent_id, position, created_at, updated_at "
        "FROM blocks WHERE parent_id=? ORDER BY updated_at DESC, id DESC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, parent_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        BlockRow row;
        row.id = ColumnText(stmt.stmt, 0);
        row.type = ColumnText(stmt.stmt, 1);
        row.parent_id = ColumnTextOptional(stmt.stmt, 2);
        row.position = ColumnInt64(stmt.stmt, 3);
        row.created_at_ms = ColumnInt64(stmt.stmt, 4);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 5);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::ListChildrenOrdered(const std::string &parent_id,
                                     std::vector<BlockWithProperties> *out,
                                     std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT id, type, parent_id, position, created_at, updated_at "
        "FROM blocks WHERE parent_id=? ORDER BY position ASC, created_at ASC, id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, parent_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        BlockRow block;
        block.id = ColumnText(stmt.stmt, 0);
        block.type = ColumnText(stmt.stmt, 1);
        block.parent_id = ColumnTextOptional(stmt.stmt, 2);
        block.position = ColumnInt64(stmt.stmt, 3);
        block.created_at_ms = ColumnInt64(stmt.stmt, 4);
        block.updated_at_ms = ColumnInt64(stmt.stmt, 5);

        PropertyMap props;
        if (!GetProperties(block.id, &props, error))
        {
          return false;
        }
        BlockWithProperties row;
        row.block = std::move(block);
        row.properties = std::move(props);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::MoveChildBlock(const std::string &parent_id, const std::string &block_id,
                                int new_index, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (parent_id.empty())
    {
      if (error)
        *error = "parent_id is required";
      return false;
    }
    if (block_id.empty())
    {
      if (error)
        *error = "block_id is required";
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    std::vector<ChildEntry> siblings;
    if (!LoadChildEntries(db, parent_id, &siblings, error))
    {
      return false;
    }
    auto it = std::find_if(siblings.begin(), siblings.end(),
                           [&](const ChildEntry &entry)
                           { return entry.id == block_id; });
    if (it == siblings.end())
    {
      if (error)
        *error = "block not found for parent";
      return false;
    }
    const int current_index = static_cast<int>(std::distance(siblings.begin(), it));
    const int64_t current_position = it->position;
    siblings.erase(it);

    const int clamped_index = ClampIndex(new_index, siblings.size());
    if (clamped_index == current_index)
    {
      return txn.Commit(error);
    }

    bool needs_normalize = false;
    int64_t new_position = ComputeInsertPosition(siblings, clamped_index, &needs_normalize);
    if (needs_normalize)
    {
      if (!NormalizeChildPositions(db, &siblings, error))
      {
        return false;
      }
      new_position = ComputeInsertPositionAfterNormalize(siblings, clamped_index);
    }
    if (new_position == current_position && !needs_normalize)
    {
      return txn.Commit(error);
    }

    const int64_t now_ms = NowUnixMs();
    const char *sql =
        "UPDATE blocks SET position=?, updated_at=? WHERE id=? AND parent_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(new_position));
    sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(now_ms));
    sqlite3_bind_text(stmt.stmt, 3, block_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 4, parent_id.c_str(), -1, SQLITE_TRANSIENT);
    if (!StepDone(db, stmt.stmt, error))
    {
      return false;
    }

    return txn.Commit(error);
  }

  bool StoreApi::ReparentBlock(const std::string &block_id, const std::string &new_parent_id,
                               int insert_index, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (block_id.empty())
    {
      if (error)
        *error = "block_id is required";
      return false;
    }
    if (new_parent_id.empty())
    {
      if (error)
        *error = "new_parent_id is required";
      return false;
    }
    if (!BlockExists(db, block_id, error))
    {
      if (error && error->empty())
      {
        *error = "block not found";
      }
      return false;
    }
    if (!BlockExists(db, new_parent_id, error))
    {
      if (error && error->empty())
      {
        *error = "parent block not found";
      }
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    std::vector<ChildEntry> siblings;
    if (!LoadChildEntries(db, new_parent_id, &siblings, error))
    {
      return false;
    }
    siblings.erase(std::remove_if(siblings.begin(), siblings.end(),
                                  [&](const ChildEntry &entry)
                                  {
                                    return entry.id == block_id;
                                  }),
                   siblings.end());
    bool needs_normalize = false;
    int64_t position = ComputeInsertPosition(siblings, insert_index, &needs_normalize);
    if (needs_normalize)
    {
      if (!NormalizeChildPositions(db, &siblings, error))
      {
        return false;
      }
      position = ComputeInsertPositionAfterNormalize(siblings, insert_index);
    }

    const int64_t now_ms = NowUnixMs();
    const char *sql =
        "UPDATE blocks SET parent_id=?, position=?, updated_at=? WHERE id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, new_parent_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(position));
    sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(now_ms));
    sqlite3_bind_text(stmt.stmt, 4, block_id.c_str(), -1, SQLITE_TRANSIENT);
    if (!StepDone(db, stmt.stmt, error))
    {
      return false;
    }

    return txn.Commit(error);
  }

  bool StoreApi::UpsertProperty(const std::string &block_id, const std::string &key,
                                const std::string &value_type,
                                const std::string &value_json, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    if (!BlockExists(db, block_id, error))
    {
      if (error && error->empty())
      {
        *error = "block not found";
      }
      return false;
    }

    std::string canon_json;
    if (!CanonicalizeJsonString(value_json, &canon_json, error))
    {
      return false;
    }
    if (!ValidateValueSize(canon_json, error))
    {
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    {
      const char *sql =
          "INSERT INTO properties (block_id, key, value_type, value_json) "
          "VALUES (?, ?, ?, ?) "
          "ON CONFLICT(block_id, key) DO UPDATE SET "
          "value_type=excluded.value_type, value_json=excluded.value_json";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 3, value_type.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 4, canon_json.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }

    {
      const char *sql = "UPDATE blocks SET updated_at=? WHERE id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
        return false;
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 2, block_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
        return false;
    }

    return txn.Commit(error);
  }

  bool StoreApi::DeleteProperty(const std::string &block_id, const std::string &key,
                                std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    if (!BlockExists(db, block_id, error))
    {
      if (error && error->empty())
      {
        *error = "block not found";
      }
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    {
      const char *sql = "DELETE FROM properties WHERE block_id=? AND key=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
        return false;
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
        return false;
    }

    {
      const char *sql = "UPDATE blocks SET updated_at=? WHERE id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
        return false;
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 2, block_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
        return false;
    }

    return txn.Commit(error);
  }

  bool StoreApi::GetProperties(const std::string &block_id, PropertyMap *out,
                               std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT key, value_type, value_json FROM properties WHERE block_id=? ORDER BY key";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        PropertyValue value;
        const std::string key = ColumnText(stmt.stmt, 0);
        value.value_type = ColumnText(stmt.stmt, 1);
        value.value_json = ColumnText(stmt.stmt, 2);
        (*out)[key] = std::move(value);
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::AddRelation(const std::string &from_id, const std::string &to_id,
                             const std::string &rel_type, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    const char *sql =
        "INSERT OR IGNORE INTO relations (from_block_id, to_block_id, rel_type) "
        "VALUES (?, ?, ?)";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, from_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, to_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, rel_type.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::RemoveRelation(const std::string &from_id, const std::string &to_id,
                                const std::string &rel_type, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    const char *sql =
        "DELETE FROM relations WHERE from_block_id=? AND to_block_id=? AND rel_type=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, from_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, to_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, rel_type.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::ListRelationsFrom(const std::string &from_id, const std::string &rel_type,
                                   std::vector<RelationRow> *out,
                                   std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT from_block_id, to_block_id, rel_type FROM relations "
        "WHERE from_block_id=? AND rel_type=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, from_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, rel_type.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        RelationRow row;
        row.from_id = ColumnText(stmt.stmt, 0);
        row.to_id = ColumnText(stmt.stmt, 1);
        row.rel_type = ColumnText(stmt.stmt, 2);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::ListRelationsTo(const std::string &to_id, const std::string &rel_type,
                                 std::vector<RelationRow> *out,
                                 std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT from_block_id, to_block_id, rel_type FROM relations "
        "WHERE to_block_id=? AND rel_type=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, to_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, rel_type.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        RelationRow row;
        row.from_id = ColumnText(stmt.stmt, 0);
        row.to_id = ColumnText(stmt.stmt, 1);
        row.rel_type = ColumnText(stmt.stmt, 2);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::ListOrphanBlocks(int limit, std::vector<BlockRow> *out,
                                  std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    if (limit <= 0)
    {
      limit = 50;
    }

    const char *sql =
        "SELECT b.id, b.type, b.parent_id, b.position, b.created_at, b.updated_at "
        "FROM blocks b "
        "LEFT JOIN blocks p ON b.parent_id = p.id "
        "WHERE b.parent_id IS NOT NULL AND p.id IS NULL "
        "ORDER BY b.updated_at DESC, b.id DESC LIMIT ?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(limit));
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        BlockRow row;
        row.id = ColumnText(stmt.stmt, 0);
        row.type = ColumnText(stmt.stmt, 1);
        row.parent_id = ColumnTextOptional(stmt.stmt, 2);
        row.position = ColumnInt64(stmt.stmt, 3);
        row.created_at_ms = ColumnInt64(stmt.stmt, 4);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 5);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::CountChildBlocks(const std::string &parent_id, int64_t *out,
                                  std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    *out = 0;

    const char *sql = "SELECT COUNT(*) FROM blocks WHERE parent_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, parent_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      *out = ColumnInt64(stmt.stmt, 0);
      return true;
    }
    if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::CountRelationsForBlock(const std::string &block_id, int64_t *out_from,
                                        int64_t *out_to, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out_from || !out_to)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    *out_from = 0;
    *out_to = 0;

    {
      const char *sql = "SELECT COUNT(*) FROM relations WHERE from_block_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out_from = ColumnInt64(stmt.stmt, 0);
      }
      else if (rc != SQLITE_DONE)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
    }

    {
      const char *sql = "SELECT COUNT(*) FROM relations WHERE to_block_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, block_id.c_str(), -1, SQLITE_TRANSIENT);
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        *out_to = ColumnInt64(stmt.stmt, 0);
      }
      else if (rc != SQLITE_DONE)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
    }

    return true;
  }

  bool StoreApi::ListDanglingRelations(int limit,
                                       std::vector<RelationIntegrityRow> *out,
                                       std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    if (limit <= 0)
    {
      limit = 50;
    }

    const char *sql =
        "SELECT r.from_block_id, r.to_block_id, r.rel_type, "
        "bfrom.id IS NULL, bto.id IS NULL "
        "FROM relations r "
        "LEFT JOIN blocks bfrom ON bfrom.id = r.from_block_id "
        "LEFT JOIN blocks bto ON bto.id = r.to_block_id "
        "WHERE bfrom.id IS NULL OR bto.id IS NULL "
        "LIMIT ?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(limit));
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        RelationIntegrityRow row;
        row.relation.from_id = ColumnText(stmt.stmt, 0);
        row.relation.to_id = ColumnText(stmt.stmt, 1);
        row.relation.rel_type = ColumnText(stmt.stmt, 2);
        row.missing_from = sqlite3_column_int(stmt.stmt, 3) != 0;
        row.missing_to = sqlite3_column_int(stmt.stmt, 4) != 0;
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::CountDanglingRelations(int64_t *out, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    *out = 0;

    const char *sql =
        "SELECT COUNT(*) "
        "FROM relations r "
        "LEFT JOIN blocks bfrom ON bfrom.id = r.from_block_id "
        "LEFT JOIN blocks bto ON bto.id = r.to_block_id "
        "WHERE bfrom.id IS NULL OR bto.id IS NULL";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      *out = ColumnInt64(stmt.stmt, 0);
      return true;
    }
    if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::RemoveDanglingRelations(int64_t *out_removed, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out_removed)
    {
      if (error)
        *error = "out_removed is null";
      return false;
    }
    *out_removed = 0;

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    const char *sql =
        "DELETE FROM relations "
        "WHERE from_block_id NOT IN (SELECT id FROM blocks) "
        "   OR to_block_id NOT IN (SELECT id FROM blocks)";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    if (!StepDone(db, stmt.stmt, error))
    {
      return false;
    }
    *out_removed = static_cast<int64_t>(sqlite3_changes(db));
    return txn.Commit(error);
  }

  bool StoreApi::RunInTransaction(const std::function<bool(StoreApi &)> &fn,
                                  std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!fn)
    {
      if (error)
        *error = "transaction callback is empty";
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    if (!fn(*this))
    {
      if (error && error->empty())
      {
        *error = "transaction callback failed";
      }
      return false;
    }
    return txn.Commit(error);
  }

  bool StoreApi::UpsertSchema(const std::string &schema_id,
                              const std::optional<std::string> &name,
                              const std::string &schema_json, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    std::string canon_json;
    if (!CanonicalizeJsonString(schema_json, &canon_json, error))
    {
      return false;
    }

    const char *sql =
        "INSERT INTO schemas (schema_id, name, schema_json) VALUES (?, ?, ?) "
        "ON CONFLICT(schema_id) DO UPDATE SET "
        "name=excluded.name, schema_json=excluded.schema_json";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, schema_id.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 2, name))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 3, canon_json.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<SchemaRow> StoreApi::GetSchema(const std::string &schema_id,
                                               std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;

    const char *sql =
        "SELECT schema_id, name, schema_json FROM schemas WHERE schema_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, schema_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    SchemaRow row;
    row.schema_id = ColumnText(stmt.stmt, 0);
    row.name = ColumnTextOptional(stmt.stmt, 1);
    row.schema_json = ColumnText(stmt.stmt, 2);
    return row;
  }

  bool StoreApi::ListSchemas(std::vector<SchemaRow> *out, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql = "SELECT schema_id, name, schema_json FROM schemas";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        SchemaRow row;
        row.schema_id = ColumnText(stmt.stmt, 0);
        row.name = ColumnTextOptional(stmt.stmt, 1);
        row.schema_json = ColumnText(stmt.stmt, 2);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::GetSchemaVersion(int *version, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!version)
    {
      if (error)
        *error = "version output is null";
      return false;
    }
    *version = 0;
    const char *sql = "SELECT MAX(version) FROM schema_version";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      if (sqlite3_column_type(stmt.stmt, 0) != SQLITE_NULL)
      {
        *version = sqlite3_column_int(stmt.stmt, 0);
      }
      return true;
    }
    if (rc == SQLITE_DONE)
    {
      return true;
    }
    if (error)
      *error = sqlite3_errmsg(db);
    return false;
  }

  bool StoreApi::ListSchemaVersions(std::vector<SchemaVersionRow> *out,
                                    std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql = "SELECT version, applied_at FROM schema_version ORDER BY version";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        SchemaVersionRow row;
        row.version = sqlite3_column_int(stmt.stmt, 0);
        row.applied_at_ms = ColumnInt64(stmt.stmt, 1);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::UpsertView(const std::string &view_id, const std::string &schema_id,
                            const std::optional<std::string> &name,
                            const std::string &view_type, const std::string &view_json,
                            std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;

    std::string canon_json;
    if (!CanonicalizeJsonString(view_json, &canon_json, error))
    {
      return false;
    }

    const char *sql =
        "INSERT INTO views (view_id, schema_id, name, view_type, view_json) "
        "VALUES (?, ?, ?, ?, ?) "
        "ON CONFLICT(view_id) DO UPDATE SET "
        "schema_id=excluded.schema_id, name=excluded.name, "
        "view_type=excluded.view_type, view_json=excluded.view_json";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, view_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, schema_id.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 3, name))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 4, view_type.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 5, canon_json.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::ListViews(const std::string &schema_id, std::vector<ViewRow> *out,
                           std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql =
        "SELECT view_id, schema_id, name, view_type, view_json "
        "FROM views WHERE schema_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, schema_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        ViewRow row;
        row.view_id = ColumnText(stmt.stmt, 0);
        row.schema_id = ColumnText(stmt.stmt, 1);
        row.name = ColumnTextOptional(stmt.stmt, 2);
        row.view_type = ColumnText(stmt.stmt, 3);
        row.view_json = ColumnText(stmt.stmt, 4);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  std::optional<ViewRow> StoreApi::GetView(const std::string &view_id,
                                           std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;

    const char *sql =
        "SELECT view_id, schema_id, name, view_type, view_json FROM views WHERE view_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, view_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
      return std::nullopt;
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    ViewRow row;
    row.view_id = ColumnText(stmt.stmt, 0);
    row.schema_id = ColumnText(stmt.stmt, 1);
    row.name = ColumnTextOptional(stmt.stmt, 2);
    row.view_type = ColumnText(stmt.stmt, 3);
    row.view_json = ColumnText(stmt.stmt, 4);
    return row;
  }

  bool StoreApi::CreateWorkspace(const std::string &name,
                                 const std::optional<std::string> &layout_version,
                                 const std::optional<std::string> &ui_prefs_json,
                                 bool set_default,
                                 WorkspaceRow *out,
                                 std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }

    bool make_default = set_default;
    if (!make_default)
    {
      const char *sql = "SELECT 1 FROM workspaces WHERE is_default=1 LIMIT 1";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        make_default = false;
      }
      else if (rc == SQLITE_DONE)
      {
        make_default = true;
      }
      else
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
    }

    const int64_t now_ms = NowUnixMs();
    WorkspaceRow row;
    row.workspace_id = NewUuidV4();
    row.name = name.empty() ? "Workspace" : name;
    row.created_at_ms = now_ms;
    row.updated_at_ms = now_ms;
    row.last_opened_at_ms = now_ms;
    row.is_default = make_default;
    row.layout_version = layout_version;
    row.ui_prefs_json = ui_prefs_json;

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    if (make_default)
    {
      const char *clear_sql = "UPDATE workspaces SET is_default=0";
      ScopedStmt stmt;
      if (!Prepare(db, clear_sql, &stmt.stmt, error))
      {
        return false;
      }
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    if (!UpsertWorkspaceRow(row, error))
    {
      return false;
    }
    if (!txn.Commit(error))
    {
      return false;
    }
    *out = row;
    return true;
  }

  bool StoreApi::UpsertWorkspaceRow(const WorkspaceRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    const char *sql =
        "INSERT INTO workspaces (workspace_id, name, created_at_ms, updated_at_ms, "
        "last_opened_at_ms, is_default, layout_version, ui_prefs) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(workspace_id) DO UPDATE SET "
        "name=excluded.name, updated_at_ms=excluded.updated_at_ms, "
        "last_opened_at_ms=excluded.last_opened_at_ms, "
        "is_default=excluded.is_default, layout_version=excluded.layout_version, "
        "ui_prefs=excluded.ui_prefs";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(row.updated_at_ms));
    sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(row.last_opened_at_ms));
    sqlite3_bind_int(stmt.stmt, 6, row.is_default ? 1 : 0);
    if (!BindOptionalText(stmt.stmt, 7, row.layout_version))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    if (!BindOptionalText(stmt.stmt, 8, row.ui_prefs_json))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<WorkspaceRow> StoreApi::GetWorkspace(const std::string &workspace_id,
                                                     std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    const char *sql =
        "SELECT workspace_id, name, created_at_ms, updated_at_ms, "
        "last_opened_at_ms, is_default, layout_version, ui_prefs "
        "FROM workspaces WHERE workspace_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
      return std::nullopt;
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    WorkspaceRow row;
    row.workspace_id = ColumnText(stmt.stmt, 0);
    row.name = ColumnText(stmt.stmt, 1);
    row.created_at_ms = ColumnInt64(stmt.stmt, 2);
    row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
    row.last_opened_at_ms = ColumnInt64(stmt.stmt, 4);
    row.is_default = sqlite3_column_int(stmt.stmt, 5) != 0;
    row.layout_version = ColumnTextOptional(stmt.stmt, 6);
    row.ui_prefs_json = ColumnTextOptional(stmt.stmt, 7);
    return row;
  }

  bool StoreApi::ListWorkspaces(std::vector<WorkspaceRow> *out, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT workspace_id, name, created_at_ms, updated_at_ms, "
        "last_opened_at_ms, is_default, layout_version, ui_prefs "
        "FROM workspaces ORDER BY last_opened_at_ms DESC, updated_at_ms DESC, "
        "workspace_id DESC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        WorkspaceRow row;
        row.workspace_id = ColumnText(stmt.stmt, 0);
        row.name = ColumnText(stmt.stmt, 1);
        row.created_at_ms = ColumnInt64(stmt.stmt, 2);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
        row.last_opened_at_ms = ColumnInt64(stmt.stmt, 4);
        row.is_default = sqlite3_column_int(stmt.stmt, 5) != 0;
        row.layout_version = ColumnTextOptional(stmt.stmt, 6);
        row.ui_prefs_json = ColumnTextOptional(stmt.stmt, 7);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeleteWorkspace(const std::string &workspace_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql =
          "DELETE FROM pane_env_bindings "
          "WHERE pane_id IN (SELECT node_id FROM desktop_nodes WHERE workspace_id=?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql =
          "DELETE FROM folder_items "
          "WHERE folder_id IN (SELECT node_id FROM desktop_nodes WHERE workspace_id=?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM desktop_edges WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM desktop_node_legacy_map WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM desktop_nodes WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM workspaces WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::SetDefaultWorkspace(const std::string &workspace_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    if (!WorkspaceExists(db, workspace_id, error))
    {
      if (error && error->empty())
      {
        *error = "workspace not found";
      }
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql = "UPDATE workspaces SET is_default=0";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql =
          "UPDATE workspaces SET is_default=1, updated_at_ms=? WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 2, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::UpdateWorkspaceLastOpened(const std::string &workspace_id,
                                           int64_t last_opened_at_ms,
                                           std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    const char *sql =
        "UPDATE workspaces SET last_opened_at_ms=?, updated_at_ms=? "
        "WHERE workspace_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    const auto now_ms = (last_opened_at_ms > 0) ? last_opened_at_ms : NowUnixMs();
    sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(now_ms));
    sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(NowUnixMs()));
    sqlite3_bind_text(stmt.stmt, 3, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::CreateTab(const std::string &workspace_id, const std::string &title_last,
                           const std::string &url_last, const std::string &color,
                           const std::string &resume_state,
                           const std::optional<std::string> &last_scroll_json,
                           const std::optional<std::string> &offline_artifacts_json,
                           TabRow *out, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    if (!WorkspaceExists(db, workspace_id, error))
    {
      if (error && error->empty())
      {
        *error = "workspace not found";
      }
      return false;
    }
    int64_t next_pos = 0;
    if (!NextTabPosition(db, workspace_id, &next_pos, error))
    {
      return false;
    }
    TabRow row;
    row.tab_id = NewUuidV4();
    row.workspace_id = workspace_id;
    row.title_last = title_last;
    row.url_last = url_last;
    row.color = color;
    row.resume_state = resume_state.empty() ? "unloaded" : resume_state;
    row.last_scroll_json = last_scroll_json;
    row.offline_artifacts_json = offline_artifacts_json;
    row.position = next_pos;

    auto to_optional = [](const std::string &value) -> std::optional<std::string>
    {
      if (value.empty())
      {
        return std::nullopt;
      }
      return value;
    };

    // Legacy tab.create is now backed by a closed pane placeholder node.
    DesktopNodeRow placeholder;
    if (!CreateDesktopNode(workspace_id, "pane", "closed",
                           to_optional(row.title_last),
                           to_optional(row.url_last),
                           std::nullopt,
                           to_optional(row.color),
                           false,
                           to_optional(row.resume_state),
                           row.last_scroll_json,
                           row.offline_artifacts_json,
                           std::nullopt,
                           120.0 + (static_cast<double>(next_pos) * 36.0),
                           120.0 + (static_cast<double>(next_pos) * 24.0),
                           960.0,
                           640.0,
                           std::optional<int64_t>(next_pos),
                           false,
                           std::optional<std::string>(row.tab_id),
                           &placeholder,
                           error))
    {
      return false;
    }
    if (!UpsertLegacyNodeMapping(db, workspace_id, "tab", row.tab_id, placeholder.node_id, error))
    {
      return false;
    }
    *out = row;
    return true;
  }

  bool StoreApi::UpsertTabRow(const TabRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.tab_id.empty())
    {
      if (error)
        *error = "tab_id is required";
      return false;
    }
    if (row.workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    auto to_optional = [](const std::string &value) -> std::optional<std::string>
    {
      if (value.empty())
      {
        return std::nullopt;
      }
      return value;
    };
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql =
          "UPDATE desktop_nodes "
          "SET workspace_id=?, title=?, url=?, color=?, resume_state=?, "
          "last_scroll=?, offline_artifacts=?, updated_at_ms=? "
          "WHERE node_type='pane' AND (source_tab_id=? OR node_id=?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, row.workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!BindOptionalText(stmt.stmt, 2, to_optional(row.title_last)))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      if (!BindOptionalText(stmt.stmt, 3, to_optional(row.url_last)))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      if (!BindOptionalText(stmt.stmt, 4, to_optional(row.color)))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      if (!BindOptionalText(stmt.stmt, 5, to_optional(row.resume_state)))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      if (!BindOptionalText(stmt.stmt, 6, row.last_scroll_json))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      if (!BindOptionalText(stmt.stmt, 7, row.offline_artifacts_json))
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 8, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 9, row.tab_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 10, row.tab_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    if (sqlite3_changes(db) == 0)
    {
      DesktopNodeRow placeholder;
      if (!CreateDesktopNode(row.workspace_id,
                             "pane",
                             "closed",
                             to_optional(row.title_last),
                             to_optional(row.url_last),
                             std::nullopt,
                             to_optional(row.color),
                             false,
                             to_optional(row.resume_state),
                             row.last_scroll_json,
                             row.offline_artifacts_json,
                             std::nullopt,
                             120.0 + (static_cast<double>(row.position) * 36.0),
                             120.0 + (static_cast<double>(row.position) * 24.0),
                             960.0,
                             640.0,
                             std::optional<int64_t>(row.position),
                             false,
                             std::optional<std::string>(row.tab_id),
                             &placeholder,
                             error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  std::optional<TabRow> StoreApi::GetTab(const std::string &tab_id,
                                         std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    const char *sql =
        "SELECT workspace_id, title, url, color, resume_state, "
        "last_scroll, offline_artifacts, z_index, source_tab_id, node_id "
        "FROM desktop_nodes "
        "WHERE node_type='pane' AND (source_tab_id=? OR node_id=?) "
        "ORDER BY CASE WHEN state='open' THEN 0 ELSE 1 END, z_index ASC, node_id ASC "
        "LIMIT 1";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, tab_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, tab_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
      return std::nullopt;
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    TabRow row;
    const auto source_tab = ColumnTextOptional(stmt.stmt, 8);
    const auto node_id = ColumnText(stmt.stmt, 9);
    row.tab_id = source_tab && !source_tab->empty() ? *source_tab : node_id;
    row.workspace_id = ColumnText(stmt.stmt, 0);
    row.title_last = ColumnTextOptional(stmt.stmt, 1).value_or("");
    row.url_last = ColumnTextOptional(stmt.stmt, 2).value_or("");
    row.color = ColumnTextOptional(stmt.stmt, 3).value_or("");
    row.resume_state = ColumnTextOptional(stmt.stmt, 4).value_or("unloaded");
    row.last_scroll_json = ColumnTextOptional(stmt.stmt, 5);
    row.offline_artifacts_json = ColumnTextOptional(stmt.stmt, 6);
    row.position = ColumnInt64(stmt.stmt, 7);
    return row;
  }

  bool StoreApi::ListTabs(const std::string &workspace_id, std::vector<TabRow> *out,
                          std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT node_id, workspace_id, title, url, color, resume_state, "
        "last_scroll, offline_artifacts, z_index, source_tab_id "
        "FROM desktop_nodes "
        "WHERE workspace_id=? AND node_type='pane' "
        "ORDER BY z_index ASC, node_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    std::unordered_set<std::string> seen;
    int64_t position = 0;
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        const auto source_tab = ColumnTextOptional(stmt.stmt, 9);
        const auto node_id = ColumnText(stmt.stmt, 0);
        const std::string tab_id =
            source_tab && !source_tab->empty() ? *source_tab : node_id;
        if (!seen.insert(tab_id).second)
        {
          continue;
        }
        TabRow row;
        row.tab_id = tab_id;
        row.workspace_id = ColumnText(stmt.stmt, 1);
        row.title_last = ColumnTextOptional(stmt.stmt, 2).value_or("");
        row.url_last = ColumnTextOptional(stmt.stmt, 3).value_or("");
        row.color = ColumnTextOptional(stmt.stmt, 4).value_or("");
        row.resume_state = ColumnTextOptional(stmt.stmt, 5).value_or("unloaded");
        row.last_scroll_json = ColumnTextOptional(stmt.stmt, 6);
        row.offline_artifacts_json = ColumnTextOptional(stmt.stmt, 7);
        row.position = position++;
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeleteTab(const std::string &tab_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (tab_id.empty())
    {
      if (error)
        *error = "tab_id is required";
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql =
          "DELETE FROM desktop_nodes "
          "WHERE node_type='pane' AND (source_tab_id=? OR node_id=?)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 2, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql =
          "DELETE FROM desktop_node_legacy_map WHERE legacy_kind='tab' AND legacy_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql =
          "DELETE FROM desktop_node_legacy_map "
          "WHERE legacy_kind='pane' AND NOT EXISTS "
          "(SELECT 1 FROM desktop_nodes dn WHERE dn.node_id=desktop_node_legacy_map.node_id)";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::ReorderTabs(const std::string &workspace_id,
                             const std::vector<std::string> &ordered_ids,
                             std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    std::vector<TabRow> current;
    if (!ListTabs(workspace_id, &current, error))
    {
      return false;
    }
    std::unordered_set<std::string> seen;
    std::vector<std::string> ordered;
    ordered.reserve(current.size());
    for (const auto &tab_id : ordered_ids)
    {
      if (tab_id.empty())
        continue;
      auto it = std::find_if(current.begin(), current.end(),
                             [&](const TabRow &row)
                             { return row.tab_id == tab_id; });
      if (it == current.end())
      {
        continue;
      }
      if (seen.insert(tab_id).second)
      {
        ordered.push_back(tab_id);
      }
    }
    for (const auto &row : current)
    {
      if (seen.insert(row.tab_id).second)
      {
        ordered.push_back(row.tab_id);
      }
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    const char *sql =
        "UPDATE desktop_nodes "
        "SET z_index=?, updated_at_ms=? "
        "WHERE workspace_id=? AND node_type='pane' AND (source_tab_id=? OR node_id=?)";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    int64_t pos = 0;
    const int64_t now_ms = NowUnixMs();
    for (const auto &tab_id : ordered)
    {
      sqlite3_reset(stmt.stmt);
      sqlite3_clear_bindings(stmt.stmt);
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(pos++));
      sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(now_ms));
      sqlite3_bind_text(stmt.stmt, 3, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 4, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 5, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::CreatePane(const std::string &workspace_id, const std::string &tab_id,
                            double x, double y, double w, double h,
                            std::optional<int64_t> z_index, bool is_focused,
                            PaneRow *out, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (workspace_id.empty() || tab_id.empty())
    {
      if (error)
        *error = "workspace_id and tab_id are required";
      return false;
    }
    if (!WorkspaceExists(db, workspace_id, error))
    {
      if (error && error->empty())
      {
        *error = "workspace not found";
      }
      return false;
    }
    auto tab = GetTab(tab_id, error);
    if (!tab)
    {
      if (error && error->empty())
      {
        *error = "tab not found";
      }
      return false;
    }

    int64_t next_z = 0;
    if (z_index)
    {
      next_z = *z_index;
    }
    else if (!NextPaneZIndex(db, workspace_id, &next_z, error))
    {
      return false;
    }

    auto to_optional = [](const std::string &value) -> std::optional<std::string>
    {
      if (value.empty())
      {
        return std::nullopt;
      }
      return value;
    };

    DesktopNodeRow node;
    if (!CreateDesktopNode(workspace_id,
                           "pane",
                           "open",
                           to_optional(tab->title_last),
                           to_optional(tab->url_last),
                           std::nullopt,
                           to_optional(tab->color),
                           false,
                           to_optional(tab->resume_state),
                           tab->last_scroll_json,
                           tab->offline_artifacts_json,
                           std::nullopt,
                           x,
                           y,
                           w,
                           h,
                           std::optional<int64_t>(next_z),
                           is_focused,
                           std::optional<std::string>(tab_id),
                           &node,
                           error))
    {
      return false;
    }
    if (!UpsertLegacyNodeMapping(db, workspace_id, "pane", node.node_id, node.node_id, error))
    {
      return false;
    }
    if (!UpsertLegacyNodeMapping(db, workspace_id, "tab", tab_id, node.node_id, error))
    {
      return false;
    }

    // Remove closed placeholders for this tab after creating a real pane.
    {
      const char *cleanup_sql =
          "DELETE FROM desktop_nodes "
          "WHERE workspace_id=? AND node_type='pane' AND state='closed' "
          "AND source_tab_id=? AND node_id<>?";
      ScopedStmt cleanup_stmt;
      if (!Prepare(db, cleanup_sql, &cleanup_stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(cleanup_stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(cleanup_stmt.stmt, 2, tab_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(cleanup_stmt.stmt, 3, node.node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, cleanup_stmt.stmt, error))
      {
        return false;
      }
    }

    PaneRow row;
    row.pane_id = node.node_id;
    row.workspace_id = node.workspace_id;
    row.tab_id = node.source_tab_id.value_or(node.node_id);
    row.note = node.note.value_or("");
    row.x = node.x;
    row.y = node.y;
    row.w = node.w;
    row.h = node.h;
    row.z_index = node.z_index;
    row.is_focused = node.is_focused;
    *out = row;
    return true;
  }

  bool StoreApi::UpsertPaneRow(const PaneRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.pane_id.empty())
    {
      if (error)
        *error = "pane_id is required";
      return false;
    }
    auto node = GetDesktopNode(row.pane_id, error);
    if (!node)
    {
      node = DesktopNodeRow{};
      node->node_id = row.pane_id;
      node->workspace_id = row.workspace_id;
      node->node_type = "pane";
      node->state = "open";
      node->source_tab_id = row.tab_id.empty() ? std::optional<std::string>(row.pane_id)
                                               : std::optional<std::string>(row.tab_id);
      node->created_at_ms = NowUnixMs();
    }
    node->workspace_id = row.workspace_id;
    node->node_type = "pane";
    node->state = node->state.empty() ? "open" : node->state;
    node->source_tab_id = row.tab_id.empty() ? std::optional<std::string>(node->node_id)
                                             : std::optional<std::string>(row.tab_id);
    node->note = row.note.empty() ? std::nullopt : std::optional<std::string>(row.note);
    node->x = row.x;
    node->y = row.y;
    node->w = row.w;
    node->h = row.h;
    node->z_index = row.z_index;
    node->is_focused = row.is_focused;
    node->updated_at_ms = NowUnixMs();
    if (!UpsertDesktopNodeRow(*node, error))
    {
      return false;
    }
    if (!UpsertLegacyNodeMapping(db, node->workspace_id, "pane", node->node_id, node->node_id, error))
    {
      return false;
    }
    if (node->source_tab_id && !node->source_tab_id->empty() &&
        !UpsertLegacyNodeMapping(db, node->workspace_id, "tab", *node->source_tab_id, node->node_id, error))
    {
      return false;
    }
    return true;
  }

  std::optional<PaneRow> StoreApi::GetPane(const std::string &pane_id,
                                           std::string *error) const
  {
    auto node = GetDesktopNode(pane_id, error);
    if (!node || node->node_type != "pane")
    {
      return std::nullopt;
    }
    PaneRow row;
    row.pane_id = node->node_id;
    row.workspace_id = node->workspace_id;
    row.tab_id = node->source_tab_id.value_or(node->node_id);
    row.note = node->note.value_or("");
    row.x = node->x;
    row.y = node->y;
    row.w = node->w;
    row.h = node->h;
    row.z_index = node->z_index;
    row.is_focused = node->is_focused;
    return row;
  }

  bool StoreApi::ListPanes(const std::string &workspace_id, std::vector<PaneRow> *out,
                           std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT node_id, workspace_id, source_tab_id, note, x, y, w, h, z_index, is_focused "
        "FROM desktop_nodes "
        "WHERE workspace_id=? AND node_type='pane' "
        "ORDER BY z_index ASC, node_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        PaneRow row;
        row.pane_id = ColumnText(stmt.stmt, 0);
        row.workspace_id = ColumnText(stmt.stmt, 1);
        row.tab_id = ColumnTextOptional(stmt.stmt, 2).value_or(row.pane_id);
        row.note = ColumnTextOptional(stmt.stmt, 3).value_or("");
        row.x = ColumnDouble(stmt.stmt, 4);
        row.y = ColumnDouble(stmt.stmt, 5);
        row.w = ColumnDouble(stmt.stmt, 6);
        row.h = ColumnDouble(stmt.stmt, 7);
        row.z_index = ColumnInt64(stmt.stmt, 8);
        row.is_focused = sqlite3_column_int(stmt.stmt, 9) != 0;
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeletePane(const std::string &pane_id, std::string *error)
  {
    return DeleteDesktopNode(pane_id, error);
  }

  bool StoreApi::ReorderPanes(const std::string &workspace_id,
                              const std::vector<std::string> &ordered_ids,
                              std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    std::vector<PaneRow> current;
    if (!ListPanes(workspace_id, &current, error))
    {
      return false;
    }
    std::unordered_set<std::string> seen;
    std::vector<std::string> ordered;
    ordered.reserve(current.size());
    for (const auto &pane_id : ordered_ids)
    {
      if (pane_id.empty())
        continue;
      auto it = std::find_if(current.begin(), current.end(),
                             [&](const PaneRow &row)
                             { return row.pane_id == pane_id; });
      if (it == current.end())
      {
        continue;
      }
      if (seen.insert(pane_id).second)
      {
        ordered.push_back(pane_id);
      }
    }
    for (const auto &row : current)
    {
      if (seen.insert(row.pane_id).second)
      {
        ordered.push_back(row.pane_id);
      }
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    const char *sql =
        "UPDATE desktop_nodes SET z_index=?, updated_at_ms=? "
        "WHERE node_id=? AND workspace_id=? AND node_type='pane'";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    int64_t z = 0;
    const int64_t now_ms = NowUnixMs();
    for (const auto &pane_id : ordered)
    {
      sqlite3_reset(stmt.stmt);
      sqlite3_clear_bindings(stmt.stmt);
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(z++));
      sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(now_ms));
      sqlite3_bind_text(stmt.stmt, 3, pane_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 4, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::FocusPane(const std::string &workspace_id, const std::string &pane_id,
                           std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty() || pane_id.empty())
    {
      if (error)
        *error = "workspace_id and pane_id are required";
      return false;
    }
    if (!PaneExists(db, pane_id, error))
    {
      if (error && error->empty())
      {
        *error = "pane not found";
      }
      return false;
    }
    const char *sql =
        "UPDATE desktop_nodes "
        "SET is_focused=CASE WHEN node_id=? THEN 1 ELSE 0 END, updated_at_ms=? "
        "WHERE workspace_id=? AND node_type='pane'";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, pane_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(NowUnixMs()));
    sqlite3_bind_text(stmt.stmt, 3, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::CreateDesktopNode(const std::string &workspace_id,
                                   const std::string &node_type,
                                   const std::string &state,
                                   const std::optional<std::string> &title,
                                   const std::optional<std::string> &url,
                                   const std::optional<std::string> &note,
                                   const std::optional<std::string> &color,
                                   bool quick_resume_enabled,
                                   const std::optional<std::string> &resume_state,
                                   const std::optional<std::string> &last_scroll_json,
                                   const std::optional<std::string> &offline_artifacts_json,
                                   const std::optional<std::string> &parent_node_id,
                                   double x, double y, double w, double h,
                                   std::optional<int64_t> z_index,
                                   bool is_focused,
                                   const std::optional<std::string> &source_tab_id,
                                   DesktopNodeRow *out,
                                   std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    if (node_type.empty())
    {
      if (error)
        *error = "node_type is required";
      return false;
    }
    if (!WorkspaceExists(db, workspace_id, error))
    {
      if (error && error->empty())
      {
        *error = "workspace not found";
      }
      return false;
    }
    if (parent_node_id && !parent_node_id->empty() &&
        !DesktopNodeExists(db, *parent_node_id, error))
    {
      if (error && error->empty())
      {
        *error = "parent node not found";
      }
      return false;
    }

    int64_t next_z = 0;
    if (z_index)
    {
      next_z = *z_index;
    }
    else if (!NextDesktopNodeZIndex(db, workspace_id, &next_z, error))
    {
      return false;
    }

    const int64_t now_ms = NowUnixMs();
    DesktopNodeRow row;
    row.node_id = NewUuidV4();
    row.workspace_id = workspace_id;
    row.node_type = node_type;
    row.state = state.empty() ? "open" : state;
    row.title = title;
    row.url = url;
    row.note = note;
    row.color = color;
    row.quick_resume_enabled = quick_resume_enabled;
    row.resume_state = resume_state;
    row.last_scroll_json = last_scroll_json;
    row.offline_artifacts_json = offline_artifacts_json;
    row.parent_node_id = parent_node_id;
    row.x = x;
    row.y = y;
    row.w = w;
    row.h = h;
    row.z_index = next_z;
    row.is_focused = is_focused;
    row.source_tab_id = source_tab_id;
    row.created_at_ms = now_ms;
    row.updated_at_ms = now_ms;

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    if (is_focused)
    {
      const char *sql = "UPDATE desktop_nodes SET is_focused=0 WHERE workspace_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    if (!UpsertDesktopNodeRow(row, error))
    {
      return false;
    }
    if (!txn.Commit(error))
    {
      return false;
    }
    *out = std::move(row);
    return true;
  }

  bool StoreApi::UpsertDesktopNodeRow(const DesktopNodeRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.node_id.empty())
    {
      if (error)
        *error = "node_id is required";
      return false;
    }
    if (row.workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    if (row.node_type.empty())
    {
      if (error)
        *error = "node_type is required";
      return false;
    }
    const char *sql =
        "INSERT INTO desktop_nodes ("
        "node_id, workspace_id, node_type, state, title, url, note, color, quick_resume_enabled, "
        "resume_state, last_scroll, offline_artifacts, parent_node_id, "
        "x, y, w, h, z_index, is_focused, source_tab_id, created_at_ms, updated_at_ms"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(node_id) DO UPDATE SET "
        "workspace_id=excluded.workspace_id, node_type=excluded.node_type, "
        "state=excluded.state, title=excluded.title, url=excluded.url, note=excluded.note, "
        "color=excluded.color, quick_resume_enabled=excluded.quick_resume_enabled, "
        "resume_state=excluded.resume_state, "
        "last_scroll=excluded.last_scroll, offline_artifacts=excluded.offline_artifacts, "
        "parent_node_id=excluded.parent_node_id, x=excluded.x, y=excluded.y, "
        "w=excluded.w, h=excluded.h, z_index=excluded.z_index, "
        "is_focused=excluded.is_focused, source_tab_id=excluded.source_tab_id, "
        "updated_at_ms=excluded.updated_at_ms";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.node_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, row.node_type.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 4, row.state.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 5, row.title) ||
        !BindOptionalText(stmt.stmt, 6, row.url) ||
        !BindOptionalText(stmt.stmt, 7, row.note) ||
        !BindOptionalText(stmt.stmt, 8, row.color))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_int(stmt.stmt, 9, row.quick_resume_enabled ? 1 : 0);
    if (!BindOptionalText(stmt.stmt, 10, row.resume_state) ||
        !BindOptionalText(stmt.stmt, 11, row.last_scroll_json) ||
        !BindOptionalText(stmt.stmt, 12, row.offline_artifacts_json) ||
        !BindOptionalText(stmt.stmt, 13, row.parent_node_id))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_double(stmt.stmt, 14, row.x);
    sqlite3_bind_double(stmt.stmt, 15, row.y);
    sqlite3_bind_double(stmt.stmt, 16, row.w);
    sqlite3_bind_double(stmt.stmt, 17, row.h);
    sqlite3_bind_int64(stmt.stmt, 18, static_cast<sqlite3_int64>(row.z_index));
    sqlite3_bind_int(stmt.stmt, 19, row.is_focused ? 1 : 0);
    if (!BindOptionalText(stmt.stmt, 20, row.source_tab_id))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 21, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 22, static_cast<sqlite3_int64>(row.updated_at_ms));
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<DesktopNodeRow> StoreApi::GetDesktopNode(const std::string &node_id,
                                                          std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    const char *sql =
        "SELECT node_id, workspace_id, node_type, state, title, url, note, color, "
        "quick_resume_enabled, resume_state, last_scroll, offline_artifacts, parent_node_id, "
        "x, y, w, h, z_index, is_focused, source_tab_id, created_at_ms, updated_at_ms "
        "FROM desktop_nodes WHERE node_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    DesktopNodeRow row;
    row.node_id = ColumnText(stmt.stmt, 0);
    row.workspace_id = ColumnText(stmt.stmt, 1);
    row.node_type = ColumnText(stmt.stmt, 2);
    row.state = ColumnText(stmt.stmt, 3);
    row.title = ColumnTextOptional(stmt.stmt, 4);
    row.url = ColumnTextOptional(stmt.stmt, 5);
    row.note = ColumnTextOptional(stmt.stmt, 6);
    row.color = ColumnTextOptional(stmt.stmt, 7);
    row.quick_resume_enabled = sqlite3_column_int(stmt.stmt, 8) != 0;
    row.resume_state = ColumnTextOptional(stmt.stmt, 9);
    row.last_scroll_json = ColumnTextOptional(stmt.stmt, 10);
    row.offline_artifacts_json = ColumnTextOptional(stmt.stmt, 11);
    row.parent_node_id = ColumnTextOptional(stmt.stmt, 12);
    row.x = ColumnDouble(stmt.stmt, 13);
    row.y = ColumnDouble(stmt.stmt, 14);
    row.w = ColumnDouble(stmt.stmt, 15);
    row.h = ColumnDouble(stmt.stmt, 16);
    row.z_index = ColumnInt64(stmt.stmt, 17);
    row.is_focused = sqlite3_column_int(stmt.stmt, 18) != 0;
    row.source_tab_id = ColumnTextOptional(stmt.stmt, 19);
    row.created_at_ms = ColumnInt64(stmt.stmt, 20);
    row.updated_at_ms = ColumnInt64(stmt.stmt, 21);
    return row;
  }

  bool StoreApi::ListDesktopNodes(const std::string &workspace_id,
                                  std::vector<DesktopNodeRow> *out,
                                  std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (!BackfillDesktopNodesFromLegacy(db, workspace_id, error))
    {
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT node_id, workspace_id, node_type, state, title, url, note, color, "
        "quick_resume_enabled, resume_state, last_scroll, offline_artifacts, parent_node_id, "
        "x, y, w, h, z_index, is_focused, source_tab_id, created_at_ms, updated_at_ms "
        "FROM desktop_nodes WHERE workspace_id=? ORDER BY z_index ASC, node_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        DesktopNodeRow row;
        row.node_id = ColumnText(stmt.stmt, 0);
        row.workspace_id = ColumnText(stmt.stmt, 1);
        row.node_type = ColumnText(stmt.stmt, 2);
        row.state = ColumnText(stmt.stmt, 3);
        row.title = ColumnTextOptional(stmt.stmt, 4);
        row.url = ColumnTextOptional(stmt.stmt, 5);
        row.note = ColumnTextOptional(stmt.stmt, 6);
        row.color = ColumnTextOptional(stmt.stmt, 7);
        row.quick_resume_enabled = sqlite3_column_int(stmt.stmt, 8) != 0;
        row.resume_state = ColumnTextOptional(stmt.stmt, 9);
        row.last_scroll_json = ColumnTextOptional(stmt.stmt, 10);
        row.offline_artifacts_json = ColumnTextOptional(stmt.stmt, 11);
        row.parent_node_id = ColumnTextOptional(stmt.stmt, 12);
        row.x = ColumnDouble(stmt.stmt, 13);
        row.y = ColumnDouble(stmt.stmt, 14);
        row.w = ColumnDouble(stmt.stmt, 15);
        row.h = ColumnDouble(stmt.stmt, 16);
        row.z_index = ColumnInt64(stmt.stmt, 17);
        row.is_focused = sqlite3_column_int(stmt.stmt, 18) != 0;
        row.source_tab_id = ColumnTextOptional(stmt.stmt, 19);
        row.created_at_ms = ColumnInt64(stmt.stmt, 20);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 21);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeleteDesktopNode(const std::string &node_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (node_id.empty())
    {
      if (error)
        *error = "node_id is required";
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql = "DELETE FROM folder_items WHERE folder_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql =
          "UPDATE desktop_edges SET broken=1, updated_at_ms=? "
          "WHERE from_node_id=? OR to_node_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 2, node_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_text(stmt.stmt, 3, node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM desktop_node_legacy_map WHERE node_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM desktop_nodes WHERE node_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::ReorderDesktopNodes(const std::string &workspace_id,
                                     const std::vector<std::string> &ordered_ids,
                                     std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty())
    {
      if (error)
        *error = "workspace_id is required";
      return false;
    }
    std::vector<DesktopNodeRow> current;
    if (!ListDesktopNodes(workspace_id, &current, error))
    {
      return false;
    }

    std::unordered_set<std::string> seen;
    std::vector<std::string> ordered;
    ordered.reserve(current.size());
    for (const auto &node_id : ordered_ids)
    {
      if (node_id.empty())
      {
        continue;
      }
      auto it = std::find_if(current.begin(), current.end(),
                             [&](const DesktopNodeRow &row)
                             { return row.node_id == node_id; });
      if (it == current.end())
      {
        continue;
      }
      if (seen.insert(node_id).second)
      {
        ordered.push_back(node_id);
      }
    }
    for (const auto &row : current)
    {
      if (seen.insert(row.node_id).second)
      {
        ordered.push_back(row.node_id);
      }
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    const char *sql = "UPDATE desktop_nodes SET z_index=? WHERE node_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    int64_t z = 0;
    for (const auto &node_id : ordered)
    {
      sqlite3_reset(stmt.stmt);
      sqlite3_clear_bindings(stmt.stmt);
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(z++));
      sqlite3_bind_text(stmt.stmt, 2, node_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::FocusDesktopNode(const std::string &workspace_id,
                                  const std::string &node_id,
                                  std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (workspace_id.empty() || node_id.empty())
    {
      if (error)
        *error = "workspace_id and node_id are required";
      return false;
    }
    if (!DesktopNodeExists(db, node_id, error))
    {
      if (error && error->empty())
      {
        *error = "node not found";
      }
      return false;
    }
    const char *sql =
        "UPDATE desktop_nodes SET is_focused=CASE WHEN node_id=? THEN 1 ELSE 0 END "
        "WHERE workspace_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, node_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::CreateDesktopEdge(const std::string &workspace_id,
                                   const std::string &from_node_id,
                                   const std::string &to_node_id,
                                   const std::string &relation_type,
                                   const std::optional<std::string> &label,
                                   const std::optional<std::string> &source_url,
                                   const std::optional<std::string> &source_anchor_text,
                                   bool weakened,
                                   bool broken,
                                   DesktopEdgeRow *out,
                                   std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
    {
      if (error)
        *error = "workspace_id, from_node_id and to_node_id are required";
      return false;
    }
    if (!BackfillDesktopNodesFromLegacy(db, workspace_id, error))
    {
      return false;
    }
    if (!DesktopNodeExists(db, from_node_id, error) ||
        !DesktopNodeExists(db, to_node_id, error))
    {
      if (error && error->empty())
      {
        *error = "source or target node not found";
      }
      return false;
    }
    const int64_t now_ms = NowUnixMs();
    DesktopEdgeRow row;
    row.edge_id = NewUuidV4();
    row.workspace_id = workspace_id;
    row.from_node_id = from_node_id;
    row.to_node_id = to_node_id;
    row.relation_type = relation_type.empty() ? "reference" : relation_type;
    row.label = label;
    row.source_url = source_url;
    row.source_anchor_text = source_anchor_text;
    row.weakened = weakened;
    row.broken = broken;
    row.created_at_ms = now_ms;
    row.updated_at_ms = now_ms;
    if (!UpsertDesktopEdgeRow(row, error))
    {
      return false;
    }
    *out = std::move(row);
    return true;
  }

  bool StoreApi::UpsertDesktopEdgeRow(const DesktopEdgeRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.edge_id.empty())
    {
      if (error)
        *error = "edge_id is required";
      return false;
    }
    const char *sql =
        "INSERT INTO desktop_edges ("
        "edge_id, workspace_id, from_node_id, to_node_id, relation_type, label, "
        "source_url, source_anchor_text, weakened, broken, created_at_ms, updated_at_ms"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(edge_id) DO UPDATE SET "
        "workspace_id=excluded.workspace_id, from_node_id=excluded.from_node_id, "
        "to_node_id=excluded.to_node_id, relation_type=excluded.relation_type, "
        "label=excluded.label, source_url=excluded.source_url, "
        "source_anchor_text=excluded.source_anchor_text, weakened=excluded.weakened, "
        "broken=excluded.broken, updated_at_ms=excluded.updated_at_ms";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.edge_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, row.from_node_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 4, row.to_node_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 5, row.relation_type.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 6, row.label) ||
        !BindOptionalText(stmt.stmt, 7, row.source_url) ||
        !BindOptionalText(stmt.stmt, 8, row.source_anchor_text))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_int(stmt.stmt, 9, row.weakened ? 1 : 0);
    sqlite3_bind_int(stmt.stmt, 10, row.broken ? 1 : 0);
    sqlite3_bind_int64(stmt.stmt, 11, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 12, static_cast<sqlite3_int64>(row.updated_at_ms));
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<DesktopEdgeRow> StoreApi::GetDesktopEdge(const std::string &edge_id,
                                                          std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    const char *sql =
        "SELECT edge_id, workspace_id, from_node_id, to_node_id, relation_type, label, "
        "source_url, source_anchor_text, weakened, broken, created_at_ms, updated_at_ms "
        "FROM desktop_edges WHERE edge_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, edge_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    DesktopEdgeRow row;
    row.edge_id = ColumnText(stmt.stmt, 0);
    row.workspace_id = ColumnText(stmt.stmt, 1);
    row.from_node_id = ColumnText(stmt.stmt, 2);
    row.to_node_id = ColumnText(stmt.stmt, 3);
    row.relation_type = ColumnText(stmt.stmt, 4);
    row.label = ColumnTextOptional(stmt.stmt, 5);
    row.source_url = ColumnTextOptional(stmt.stmt, 6);
    row.source_anchor_text = ColumnTextOptional(stmt.stmt, 7);
    row.weakened = sqlite3_column_int(stmt.stmt, 8) != 0;
    row.broken = sqlite3_column_int(stmt.stmt, 9) != 0;
    row.created_at_ms = ColumnInt64(stmt.stmt, 10);
    row.updated_at_ms = ColumnInt64(stmt.stmt, 11);
    return row;
  }

  bool StoreApi::ListDesktopEdges(const std::string &workspace_id,
                                  std::vector<DesktopEdgeRow> *out,
                                  std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT edge_id, workspace_id, from_node_id, to_node_id, relation_type, label, "
        "source_url, source_anchor_text, weakened, broken, created_at_ms, updated_at_ms "
        "FROM desktop_edges WHERE workspace_id=? ORDER BY created_at_ms ASC, edge_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        DesktopEdgeRow row;
        row.edge_id = ColumnText(stmt.stmt, 0);
        row.workspace_id = ColumnText(stmt.stmt, 1);
        row.from_node_id = ColumnText(stmt.stmt, 2);
        row.to_node_id = ColumnText(stmt.stmt, 3);
        row.relation_type = ColumnText(stmt.stmt, 4);
        row.label = ColumnTextOptional(stmt.stmt, 5);
        row.source_url = ColumnTextOptional(stmt.stmt, 6);
        row.source_anchor_text = ColumnTextOptional(stmt.stmt, 7);
        row.weakened = sqlite3_column_int(stmt.stmt, 8) != 0;
        row.broken = sqlite3_column_int(stmt.stmt, 9) != 0;
        row.created_at_ms = ColumnInt64(stmt.stmt, 10);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 11);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeleteDesktopEdge(const std::string &edge_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (edge_id.empty())
    {
      if (error)
        *error = "edge_id is required";
      return false;
    }
    const char *sql = "DELETE FROM desktop_edges WHERE edge_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, edge_id.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::CreateFolderItem(const std::string &folder_id,
                                  std::optional<int64_t> item_order,
                                  const std::optional<std::string> &snapshot_ref,
                                  const std::optional<std::string> &title,
                                  const std::optional<std::string> &url,
                                  FolderItemRow *out,
                                  std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (folder_id.empty())
    {
      if (error)
        *error = "folder_id is required";
      return false;
    }
    if (!DesktopNodeExists(db, folder_id, error))
    {
      if (error && error->empty())
      {
        *error = "folder node not found";
      }
      return false;
    }
    auto folder = GetDesktopNode(folder_id, error);
    if (!folder)
    {
      if (error && error->empty())
      {
        *error = "folder node not found";
      }
      return false;
    }
    if (folder->node_type != "folder")
    {
      if (error)
        *error = "target node is not folder";
      return false;
    }

    int64_t next_order = 0;
    if (item_order)
    {
      next_order = *item_order;
    }
    else if (!NextFolderItemOrder(db, folder_id, &next_order, error))
    {
      return false;
    }

    const int64_t now_ms = NowUnixMs();
    FolderItemRow row;
    row.folder_id = folder_id;
    row.item_id = NewUuidV4();
    row.item_order = next_order;
    row.snapshot_ref = snapshot_ref;
    row.title = title;
    row.url = url;
    row.created_at_ms = now_ms;
    row.updated_at_ms = now_ms;
    if (!UpsertFolderItemRow(row, error))
    {
      return false;
    }
    *out = std::move(row);
    return true;
  }

  bool StoreApi::UpsertFolderItemRow(const FolderItemRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.folder_id.empty() || row.item_id.empty())
    {
      if (error)
        *error = "folder_id and item_id are required";
      return false;
    }
    const char *sql =
        "INSERT INTO folder_items (folder_id, item_id, item_order, snapshot_ref, title, url, "
        "created_at_ms, updated_at_ms) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(folder_id, item_id) DO UPDATE SET "
        "item_order=excluded.item_order, snapshot_ref=excluded.snapshot_ref, "
        "title=excluded.title, url=excluded.url, updated_at_ms=excluded.updated_at_ms";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.folder_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.item_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(row.item_order));
    if (!BindOptionalText(stmt.stmt, 4, row.snapshot_ref) ||
        !BindOptionalText(stmt.stmt, 5, row.title) ||
        !BindOptionalText(stmt.stmt, 6, row.url))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 7, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 8, static_cast<sqlite3_int64>(row.updated_at_ms));
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::ListFolderItems(const std::string &folder_id,
                                 std::vector<FolderItemRow> *out,
                                 std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT folder_id, item_id, item_order, snapshot_ref, title, url, "
        "created_at_ms, updated_at_ms "
        "FROM folder_items WHERE folder_id=? ORDER BY item_order ASC, item_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, folder_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        FolderItemRow row;
        row.folder_id = ColumnText(stmt.stmt, 0);
        row.item_id = ColumnText(stmt.stmt, 1);
        row.item_order = ColumnInt64(stmt.stmt, 2);
        row.snapshot_ref = ColumnTextOptional(stmt.stmt, 3);
        row.title = ColumnTextOptional(stmt.stmt, 4);
        row.url = ColumnTextOptional(stmt.stmt, 5);
        row.created_at_ms = ColumnInt64(stmt.stmt, 6);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 7);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::DeleteFolderItem(const std::string &folder_id,
                                  const std::string &item_id,
                                  std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (folder_id.empty() || item_id.empty())
    {
      if (error)
        *error = "folder_id and item_id are required";
      return false;
    }
    const char *sql = "DELETE FROM folder_items WHERE folder_id=? AND item_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, folder_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, item_id.c_str(), -1, SQLITE_TRANSIENT);
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::ListLegacyNodeMappings(const std::string &workspace_id,
                                        std::vector<LegacyNodeMapRow> *out,
                                        std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    if (!BackfillDesktopNodesFromLegacy(db, workspace_id, error))
    {
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT workspace_id, legacy_kind, legacy_id, node_id, migrated_at_ms "
        "FROM desktop_node_legacy_map WHERE workspace_id=? "
        "ORDER BY legacy_kind ASC, legacy_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, workspace_id.c_str(), -1, SQLITE_TRANSIENT);
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        LegacyNodeMapRow row;
        row.workspace_id = ColumnText(stmt.stmt, 0);
        row.legacy_kind = ColumnText(stmt.stmt, 1);
        row.legacy_id = ColumnText(stmt.stmt, 2);
        row.node_id = ColumnText(stmt.stmt, 3);
        row.migrated_at_ms = ColumnInt64(stmt.stmt, 4);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::CreateEnvironment(const std::string &name,
                                   bool set_default,
                                   EnvironmentRow *out,
                                   std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }

    EnvironmentRow row;
    row.env_id = "env_" + NewUuidV4();
    row.name = name.empty() ? "Environment" : name;
    row.is_default = set_default;
    row.created_at_ms = NowUnixMs();
    row.updated_at_ms = row.created_at_ms;

    if (set_default)
    {
      const char *sql = "UPDATE environments SET is_default=0";
      if (!Exec(db, sql, error))
      {
        return false;
      }
    }
    if (!UpsertEnvironmentRow(row, error))
    {
      return false;
    }
    if (!txn.Commit(error))
    {
      return false;
    }
    *out = std::move(row);
    return true;
  }

  bool StoreApi::UpsertEnvironmentRow(const EnvironmentRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (row.env_id.empty())
    {
      if (error)
        *error = "env_id is required";
      return false;
    }
    if (row.name.empty())
    {
      if (error)
        *error = "name is required";
      return false;
    }
    const char *sql =
        "INSERT INTO environments ("
        "env_id, name, is_default, metadata, created_at_ms, updated_at_ms"
        ") VALUES (?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(env_id) DO UPDATE SET "
        "name=excluded.name, "
        "is_default=excluded.is_default, "
        "metadata=excluded.metadata, "
        "created_at_ms=excluded.created_at_ms, "
        "updated_at_ms=excluded.updated_at_ms";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.env_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.stmt, 3, row.is_default ? 1 : 0);
    if (row.metadata_json)
    {
      sqlite3_bind_text(stmt.stmt, 4, row.metadata_json->c_str(), -1, SQLITE_TRANSIENT);
    }
    else
    {
      sqlite3_bind_null(stmt.stmt, 4);
    }
    sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 6, static_cast<sqlite3_int64>(row.updated_at_ms));
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<EnvironmentRow> StoreApi::GetEnvironment(const std::string &env_id,
                                                         std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    if (env_id.empty())
    {
      if (error)
        *error = "env_id is required";
      return std::nullopt;
    }
    const char *sql =
        "SELECT env_id, name, is_default, metadata, created_at_ms, updated_at_ms "
        "FROM environments WHERE env_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, env_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      EnvironmentRow row;
      row.env_id = ColumnText(stmt.stmt, 0);
      row.name = ColumnText(stmt.stmt, 1);
      row.is_default = sqlite3_column_int(stmt.stmt, 2) != 0;
      row.metadata_json = ColumnTextOptional(stmt.stmt, 3);
      row.created_at_ms = ColumnInt64(stmt.stmt, 4);
      row.updated_at_ms = ColumnInt64(stmt.stmt, 5);
      return row;
    }
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (error)
      *error = sqlite3_errmsg(db);
    return std::nullopt;
  }

  bool StoreApi::ListEnvironments(std::vector<EnvironmentRow> *out, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT env_id, name, is_default, metadata, created_at_ms, updated_at_ms "
        "FROM environments ORDER BY is_default DESC, name ASC, env_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        EnvironmentRow row;
        row.env_id = ColumnText(stmt.stmt, 0);
        row.name = ColumnText(stmt.stmt, 1);
        row.is_default = sqlite3_column_int(stmt.stmt, 2) != 0;
        row.metadata_json = ColumnTextOptional(stmt.stmt, 3);
        row.created_at_ms = ColumnInt64(stmt.stmt, 4);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 5);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::SetDefaultEnvironment(const std::string &env_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (env_id.empty())
    {
      if (error)
        *error = "env_id is required";
      return false;
    }
    if (!EnvironmentExists(db, env_id, error))
    {
      if (!error || error->empty())
      {
        if (error)
          *error = "environment not found";
      }
      return false;
    }
    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    if (!Exec(db, "UPDATE environments SET is_default=0", error))
    {
      return false;
    }
    const char *sql =
        "UPDATE environments SET is_default=1, updated_at_ms=? WHERE env_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
    sqlite3_bind_text(stmt.stmt, 2, env_id.c_str(), -1, SQLITE_TRANSIENT);
    if (!StepDone(db, stmt.stmt, error))
    {
      return false;
    }
    return txn.Commit(error);
  }

  bool StoreApi::DeleteEnvironment(const std::string &env_id, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (env_id.empty())
    {
      if (error)
        *error = "env_id is required";
      return false;
    }

    std::vector<EnvironmentRow> envs;
    if (!ListEnvironments(&envs, error))
    {
      return false;
    }
    const auto target_it = std::find_if(envs.begin(), envs.end(),
                                        [&](const EnvironmentRow &row)
                                        { return row.env_id == env_id; });
    if (target_it == envs.end())
    {
      if (error)
        *error = "environment not found";
      return false;
    }
    if (envs.size() <= 1)
    {
      if (error)
        *error = "cannot delete the last environment";
      return false;
    }

    std::string fallback_env_id;
    for (const auto &row : envs)
    {
      if (row.env_id == env_id)
      {
        continue;
      }
      if (fallback_env_id.empty() || row.is_default)
      {
        fallback_env_id = row.env_id;
      }
    }
    if (fallback_env_id.empty())
    {
      if (error)
        *error = "no fallback environment available";
      return false;
    }

    Transaction txn(db, error);
    if (!txn.ok())
    {
      return false;
    }
    {
      const char *sql =
          "UPDATE pane_env_bindings SET env_id=?, updated_at_ms=? WHERE env_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, fallback_env_id.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 3, env_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    {
      const char *sql = "DELETE FROM environments WHERE env_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_text(stmt.stmt, 1, env_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    if (target_it->is_default)
    {
      if (!Exec(db, "UPDATE environments SET is_default=0", error))
      {
        return false;
      }
      const char *sql =
          "UPDATE environments SET is_default=1, updated_at_ms=? WHERE env_id=?";
      ScopedStmt stmt;
      if (!Prepare(db, sql, &stmt.stmt, error))
      {
        return false;
      }
      sqlite3_bind_int64(stmt.stmt, 1, static_cast<sqlite3_int64>(NowUnixMs()));
      sqlite3_bind_text(stmt.stmt, 2, fallback_env_id.c_str(), -1, SQLITE_TRANSIENT);
      if (!StepDone(db, stmt.stmt, error))
      {
        return false;
      }
    }
    return txn.Commit(error);
  }

  bool StoreApi::BindPaneToEnvironment(const std::string &pane_id,
                                       const std::string &env_id,
                                       PaneEnvBindingRow *out,
                                       std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (pane_id.empty() || env_id.empty())
    {
      if (error)
        *error = "pane_id and env_id are required";
      return false;
    }
    bool pane_exists = PaneExists(db, pane_id, error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!pane_exists)
    {
      pane_exists = DesktopNodeExists(db, pane_id, error);
      if (error && !error->empty())
      {
        return false;
      }
    }
    if (!pane_exists)
    {
      if (!error || error->empty())
      {
        if (error)
          *error = "pane not found";
      }
      return false;
    }
    if (!EnvironmentExists(db, env_id, error))
    {
      if (!error || error->empty())
      {
        if (error)
          *error = "environment not found";
      }
      return false;
    }

    PaneEnvBindingRow row;
    row.pane_id = pane_id;
    row.env_id = env_id;
    row.created_at_ms = NowUnixMs();
    row.updated_at_ms = row.created_at_ms;

    const auto existing = GetPaneEnvironmentBinding(pane_id, error);
    if (existing)
    {
      row.created_at_ms = existing->created_at_ms;
    }

    const char *sql =
        "INSERT INTO pane_env_bindings (pane_id, env_id, created_at_ms, updated_at_ms) "
        "VALUES (?, ?, ?, ?) "
        "ON CONFLICT(pane_id) DO UPDATE SET "
        "env_id=excluded.env_id, "
        "created_at_ms=excluded.created_at_ms, "
        "updated_at_ms=excluded.updated_at_ms";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.pane_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.env_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(row.created_at_ms));
    sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(row.updated_at_ms));
    if (!StepDone(db, stmt.stmt, error))
    {
      return false;
    }
    if (out)
    {
      *out = std::move(row);
    }
    return true;
  }

  std::optional<PaneEnvBindingRow> StoreApi::GetPaneEnvironmentBinding(const std::string &pane_id,
                                                                       std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    if (pane_id.empty())
    {
      if (error)
        *error = "pane_id is required";
      return std::nullopt;
    }
    const char *sql =
        "SELECT pane_id, env_id, created_at_ms, updated_at_ms "
        "FROM pane_env_bindings WHERE pane_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, pane_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      PaneEnvBindingRow row;
      row.pane_id = ColumnText(stmt.stmt, 0);
      row.env_id = ColumnText(stmt.stmt, 1);
      row.created_at_ms = ColumnInt64(stmt.stmt, 2);
      row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
      return row;
    }
    if (rc == SQLITE_DONE)
    {
      return std::nullopt;
    }
    if (error)
      *error = sqlite3_errmsg(db);
    return std::nullopt;
  }

  bool StoreApi::ListPaneEnvironmentBindings(std::vector<PaneEnvBindingRow> *out,
                                             std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();
    const char *sql =
        "SELECT pane_id, env_id, created_at_ms, updated_at_ms "
        "FROM pane_env_bindings ORDER BY pane_id ASC";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        PaneEnvBindingRow row;
        row.pane_id = ColumnText(stmt.stmt, 0);
        row.env_id = ColumnText(stmt.stmt, 1);
        row.created_at_ms = ColumnInt64(stmt.stmt, 2);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::QueryView(const std::string &view_id, const ViewQueryParams &params,
                           ViewQueryResult *out, std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->schema_id.clear();
    out->columns.clear();
    out->rows.clear();
    out->next_cursor.reset();
    if (view_id.empty())
    {
      if (error)
        *error = "view_id is required";
      return false;
    }

    std::string err;
    const auto view = GetView(view_id, &err);
    if (!view)
    {
      if (error)
        *error = err.empty() ? "view not found" : err;
      return false;
    }
    const auto schema = GetSchema(view->schema_id, &err);
    if (!schema)
    {
      if (error)
        *error = err.empty() ? "schema not found" : err;
      return false;
    }

    SchemaSpec schema_spec;
    if (!ParseSchemaSpec(schema->schema_json, &schema_spec, &err))
    {
      if (error)
        *error = err.empty() ? "invalid schema_json" : err;
      return false;
    }
    ViewSpec view_spec;
    if (!ParseViewSpec(view->view_json, &view_spec, &err))
    {
      if (error)
        *error = err.empty() ? "invalid view_json" : err;
      return false;
    }
    if (!view_spec.schema_id.empty() && view_spec.schema_id != view->schema_id)
    {
      if (error)
        *error = "view_json schema_id mismatch";
      return false;
    }
    if (!view_spec.view_id.empty() && view_spec.view_id != view_id)
    {
      if (error)
        *error = "view_json view_id mismatch";
      return false;
    }

    out->schema_id = view->schema_id;
    out->columns = view_spec.columns;

    int limit = params.limit > 0 ? params.limit : view_spec.page_size;
    if (limit <= 0)
      limit = 50;
    if (limit > 200)
      limit = 200;

    std::string sort_key = "b.updated_at";
    bool sort_desc = true;
    if (view_spec.sort)
    {
      if (view_spec.sort->key == "created_at")
      {
        sort_key = "b.created_at";
      }
      else if (view_spec.sort->key == "updated_at")
      {
        sort_key = "b.updated_at";
      }
      std::string dir = view_spec.sort->dir;
      for (auto &c : dir)
      {
        if (c >= 'A' && c <= 'Z')
        {
          c = static_cast<char>(c - 'A' + 'a');
        }
      }
      if (dir == "asc")
      {
        sort_desc = false;
      }
    }
    const std::string sort_dir = sort_desc ? "DESC" : "ASC";
    const std::string cursor_op = sort_desc ? "<" : ">";

    enum class BindType
    {
      kText,
      kInt64,
      kNull
    };
    struct BindParam
    {
      BindType type = BindType::kNull;
      std::string text;
      int64_t int64_value = 0;
    };
    std::vector<BindParam> binds;
    std::string sql = "SELECT b.id, " + sort_key + " FROM blocks b WHERE b.type = ?";
    binds.push_back(BindParam{BindType::kText, schema_spec.block_type, 0});

    bool no_results = false;
    for (size_t i = 0; i < view_spec.filters.size(); ++i)
    {
      const auto &filter = view_spec.filters[i];
      const std::string alias = "p" + std::to_string(i);
      if (filter.op == "eq")
      {
        std::string value_json;
        try
        {
          value_json = aw::util::DumpCanonical(filter.value);
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        sql += " AND EXISTS (SELECT 1 FROM properties " + alias +
               " WHERE " + alias + ".block_id = b.id AND " + alias +
               ".key = ? AND " + alias + ".value_json = ?)";
        binds.push_back(BindParam{BindType::kText, filter.key, 0});
        binds.push_back(BindParam{BindType::kText, value_json, 0});
      }
      else if (filter.op == "contains")
      {
        if (!filter.value.is_string())
        {
          if (error)
            *error = "contains filter value must be string";
          return false;
        }
        const std::string pattern = "%" + EscapeLikePattern(filter.value.get<std::string>()) + "%";
        sql += " AND EXISTS (SELECT 1 FROM properties " + alias +
               " WHERE " + alias + ".block_id = b.id AND " + alias +
               ".key = ? AND " + alias + ".value_json LIKE ? ESCAPE '\\')";
        binds.push_back(BindParam{BindType::kText, filter.key, 0});
        binds.push_back(BindParam{BindType::kText, pattern, 0});
      }
      else if (filter.op == "in")
      {
        if (!filter.value.is_array())
        {
          if (error)
            *error = "in filter value must be array";
          return false;
        }
        const auto &values = filter.value;
        if (values.empty())
        {
          no_results = true;
          break;
        }
        std::string placeholders;
        for (size_t j = 0; j < values.size(); ++j)
        {
          if (j > 0)
            placeholders += ",";
          placeholders += "?";
        }
        sql += " AND EXISTS (SELECT 1 FROM properties " + alias +
               " WHERE " + alias + ".block_id = b.id AND " + alias +
               ".key = ? AND " + alias + ".value_json IN (" + placeholders + "))";
        binds.push_back(BindParam{BindType::kText, filter.key, 0});
        for (const auto &value : values)
        {
          std::string value_json;
          try
          {
            value_json = aw::util::DumpCanonical(value);
          }
          catch (const std::exception &e)
          {
            if (error)
              *error = e.what();
            return false;
          }
          binds.push_back(BindParam{BindType::kText, value_json, 0});
        }
      }
      else
      {
        if (error)
          *error = "unsupported filter op: " + filter.op;
        return false;
      }
    }
    if (no_results)
    {
      return true;
    }
    if (params.workspace_id && !params.workspace_id->empty())
    {
      sql +=
          " AND EXISTS (SELECT 1 FROM relations r WHERE r.from_block_id = ? "
          "AND r.to_block_id = b.id AND r.rel_type = 'workspace->snapshot')";
      binds.push_back(BindParam{BindType::kText, *params.workspace_id, 0});
    }
    if (params.cursor)
    {
      sql += " AND (" + sort_key + " " + cursor_op + " ? OR (" + sort_key + " = ? AND b.id " +
             cursor_op + " ?))";
      binds.push_back(BindParam{BindType::kInt64, "", params.cursor->updated_at_ms});
      binds.push_back(BindParam{BindType::kInt64, "", params.cursor->updated_at_ms});
      binds.push_back(BindParam{BindType::kText, params.cursor->id, 0});
    }
    sql += " ORDER BY " + sort_key + " " + sort_dir + ", b.id " + sort_dir + " LIMIT ?";
    binds.push_back(BindParam{BindType::kInt64, "", limit});

    ScopedStmt stmt;
    if (!Prepare(db, sql.c_str(), &stmt.stmt, error))
    {
      return false;
    }
    for (size_t i = 0; i < binds.size(); ++i)
    {
      const int index = static_cast<int>(i + 1);
      const auto &bind = binds[i];
      int rc = SQLITE_OK;
      if (bind.type == BindType::kText)
      {
        rc = sqlite3_bind_text(stmt.stmt, index, bind.text.c_str(), -1, SQLITE_TRANSIENT);
      }
      else if (bind.type == BindType::kInt64)
      {
        rc = sqlite3_bind_int64(stmt.stmt, index,
                                static_cast<sqlite3_int64>(bind.int64_value));
      }
      else
      {
        rc = sqlite3_bind_null(stmt.stmt, index);
      }
      if (rc != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
    }

    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        const std::string block_id = ColumnText(stmt.stmt, 0);
        const int64_t updated_at_ms = ColumnInt64(stmt.stmt, 1);
        PropertyMap props;
        if (!GetProperties(block_id, &props, error))
        {
          return false;
        }
        ViewQueryRow row;
        row.block_id = block_id;
        row.updated_at_ms = updated_at_ms;
        row.values_json.resize(out->columns.size());
        for (size_t i = 0; i < out->columns.size(); ++i)
        {
          const auto it = props.find(out->columns[i]);
          if (it != props.end())
          {
            row.values_json[i] = it->second.value_json;
          }
        }
        out->rows.push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    if (!out->rows.empty() && static_cast<int>(out->rows.size()) == limit)
    {
      const auto &last = out->rows.back();
      out->next_cursor = QueryCursor{last.updated_at_ms, last.block_id};
    }

    return true;
  }

  bool StoreApi::QueryRuns(const RunQueryParams &params, RunQueryResult *out,
                           std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->rows.clear();
    out->next_cursor.reset();

    int limit = params.limit > 0 ? params.limit : 50;

    std::optional<std::string> status_json;
    if (params.status)
    {
      try
      {
        status_json = aw::util::DumpCanonical(nlohmann::json(*params.status));
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
    }
    std::optional<std::string> origin_json;
    if (params.origin)
    {
      try
      {
        origin_json = aw::util::DumpCanonical(nlohmann::json(*params.origin));
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
    }

    const char *sql =
        "SELECT b.id, b.type, b.parent_id, b.position, b.created_at, b.updated_at "
        "FROM blocks b "
        "LEFT JOIN properties ps ON ps.block_id = b.id AND ps.key = '_status' "
        "LEFT JOIN properties po ON po.block_id = b.id AND po.key = '_origin' "
        "WHERE b.type = 'run' "
        "AND (?1 IS NULL OR ps.value_json = ?1) "
        "AND (?2 IS NULL OR po.value_json = ?2) "
        "AND (?3 IS NULL OR (b.updated_at < ?3 OR (b.updated_at = ?3 AND b.id < ?4))) "
        "ORDER BY b.updated_at DESC, b.id DESC "
        "LIMIT ?5";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    if (!BindOptionalText(stmt.stmt, 1, status_json))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    if (!BindOptionalText(stmt.stmt, 2, origin_json))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    if (params.cursor)
    {
      sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(params.cursor->updated_at_ms));
      sqlite3_bind_text(stmt.stmt, 4, params.cursor->id.c_str(), -1, SQLITE_TRANSIENT);
    }
    else
    {
      sqlite3_bind_null(stmt.stmt, 3);
      sqlite3_bind_null(stmt.stmt, 4);
    }
    sqlite3_bind_int(stmt.stmt, 5, limit);

    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        BlockRow block;
        block.id = ColumnText(stmt.stmt, 0);
        block.type = ColumnText(stmt.stmt, 1);
        block.parent_id = ColumnTextOptional(stmt.stmt, 2);
        block.position = ColumnInt64(stmt.stmt, 3);
        block.created_at_ms = ColumnInt64(stmt.stmt, 4);
        block.updated_at_ms = ColumnInt64(stmt.stmt, 5);

        PropertyMap props;
        if (!GetProperties(block.id, &props, error))
        {
          return false;
        }
        BlockWithProperties row;
        row.block = std::move(block);
        row.properties = std::move(props);
        out->rows.push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    if (!out->rows.empty() && static_cast<int>(out->rows.size()) == limit)
    {
      const auto &last = out->rows.back().block;
      out->next_cursor = QueryCursor{last.updated_at_ms, last.id};
    }

    return true;
  }

  bool StoreApi::QueryLogEventsByRun(const LogEventQueryParams &params,
                                     LogEventQueryResult *out,
                                     std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!EnsureLogIndexerTables(db, error))
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->rows.clear();
    out->next_cursor.reset();
    if (params.run_id.empty())
    {
      if (error)
        *error = "run_id is required";
      return false;
    }

    const int limit = params.limit > 0 ? params.limit : 100;

    const char *sql =
        "SELECT event_id, source, file_path, file_offset, byte_len, payload_hash, "
        "ts_ms, event_type, run_id, event_seq, summary "
        "FROM log_event_index "
        "WHERE run_id = ?1 "
        "AND (?2 IS NULL OR (ts_ms < ?2 OR (ts_ms = ?2 AND event_id < ?3))) "
        "ORDER BY ts_ms DESC, event_id DESC "
        "LIMIT ?4";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, params.run_id.c_str(), -1, SQLITE_TRANSIENT);
    if (params.cursor)
    {
      sqlite3_bind_int64(stmt.stmt, 2,
                         static_cast<sqlite3_int64>(params.cursor->ts_ms));
      sqlite3_bind_text(stmt.stmt, 3, params.cursor->event_id.c_str(), -1,
                        SQLITE_TRANSIENT);
    }
    else
    {
      sqlite3_bind_null(stmt.stmt, 2);
      sqlite3_bind_null(stmt.stmt, 3);
    }
    sqlite3_bind_int(stmt.stmt, 4, limit);

    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        LogEventIndexRow row;
        row.event_id = ColumnText(stmt.stmt, 0);
        row.source = ColumnText(stmt.stmt, 1);
        row.file_path = ColumnText(stmt.stmt, 2);
        row.file_offset = ColumnInt64(stmt.stmt, 3);
        row.byte_len = ColumnInt64(stmt.stmt, 4);
        row.payload_hash = ColumnText(stmt.stmt, 5);
        row.ts_ms = ColumnInt64(stmt.stmt, 6);
        row.event_type = ColumnText(stmt.stmt, 7);
        row.run_id = ColumnTextOptional(stmt.stmt, 8);
        row.event_seq = ColumnInt64Optional(stmt.stmt, 9);
        row.summary = ColumnTextOptional(stmt.stmt, 10);
        out->rows.push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
      {
        break;
      }
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }

    if (!out->rows.empty() && static_cast<int>(out->rows.size()) == limit)
    {
      const auto &last = out->rows.back();
      out->next_cursor = LogEventQueryCursor{last.ts_ms, last.event_id};
    }

    return true;
  }

  std::optional<LogIndexStateRow> StoreApi::GetLogIndexState(const std::string &source,
                                                             std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    if (!EnsureLogIndexerTables(db, error))
      return std::nullopt;

    const char *sql =
        "SELECT source, file_path, last_offset, updated_at "
        "FROM log_index_state WHERE source=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, source.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
      return std::nullopt;
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    LogIndexStateRow row;
    row.source = ColumnText(stmt.stmt, 0);
    row.file_path = ColumnText(stmt.stmt, 1);
    row.last_offset = ColumnInt64(stmt.stmt, 2);
    row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
    return row;
  }

  bool StoreApi::ListLogIndexStates(std::vector<LogIndexStateRow> *out,
                                    std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!EnsureLogIndexerTables(db, error))
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    out->clear();

    const char *sql = "SELECT source, file_path, last_offset, updated_at FROM log_index_state";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    while (true)
    {
      const int rc = sqlite3_step(stmt.stmt);
      if (rc == SQLITE_ROW)
      {
        LogIndexStateRow row;
        row.source = ColumnText(stmt.stmt, 0);
        row.file_path = ColumnText(stmt.stmt, 1);
        row.last_offset = ColumnInt64(stmt.stmt, 2);
        row.updated_at_ms = ColumnInt64(stmt.stmt, 3);
        out->push_back(std::move(row));
        continue;
      }
      if (rc == SQLITE_DONE)
        break;
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

  bool StoreApi::UpsertLogIndexState(const LogIndexStateRow &state, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!EnsureLogIndexerTables(db, error))
      return false;

    const char *sql =
        "INSERT INTO log_index_state (source, file_path, last_offset, updated_at) "
        "VALUES (?, ?, ?, ?) "
        "ON CONFLICT(source) DO UPDATE SET "
        "file_path=excluded.file_path, last_offset=excluded.last_offset, "
        "updated_at=excluded.updated_at";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, state.source.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, state.file_path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 3, static_cast<sqlite3_int64>(state.last_offset));
    sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(state.updated_at_ms));
    return StepDone(db, stmt.stmt, error);
  }

  bool StoreApi::InsertLogEventIndex(const LogEventIndexRow &row, std::string *error)
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!EnsureLogIndexerTables(db, error))
      return false;

    const char *sql =
        "INSERT OR IGNORE INTO log_event_index "
        "(event_id, source, file_path, file_offset, byte_len, payload_hash, "
        "ts_ms, event_type, run_id, event_seq, summary) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, row.event_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 2, row.source.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.stmt, 3, row.file_path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 4, static_cast<sqlite3_int64>(row.file_offset));
    sqlite3_bind_int64(stmt.stmt, 5, static_cast<sqlite3_int64>(row.byte_len));
    sqlite3_bind_text(stmt.stmt, 6, row.payload_hash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 7, static_cast<sqlite3_int64>(row.ts_ms));
    sqlite3_bind_text(stmt.stmt, 8, row.event_type.c_str(), -1, SQLITE_TRANSIENT);
    if (!BindOptionalText(stmt.stmt, 9, row.run_id))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    if (!BindOptionalInt64(stmt.stmt, 10, row.event_seq))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    if (!BindOptionalText(stmt.stmt, 11, row.summary))
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return StepDone(db, stmt.stmt, error);
  }

  std::optional<LogEventIndexRow> StoreApi::GetLogEventIndex(const std::string &event_id,
                                                             std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return std::nullopt;
    if (!EnsureLogIndexerTables(db, error))
      return std::nullopt;

    const char *sql =
        "SELECT event_id, source, file_path, file_offset, byte_len, payload_hash, "
        "ts_ms, event_type, run_id, event_seq, summary "
        "FROM log_event_index WHERE event_id=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return std::nullopt;
    }
    sqlite3_bind_text(stmt.stmt, 1, event_id.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_DONE)
      return std::nullopt;
    if (rc != SQLITE_ROW)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return std::nullopt;
    }
    LogEventIndexRow row;
    row.event_id = ColumnText(stmt.stmt, 0);
    row.source = ColumnText(stmt.stmt, 1);
    row.file_path = ColumnText(stmt.stmt, 2);
    row.file_offset = ColumnInt64(stmt.stmt, 3);
    row.byte_len = ColumnInt64(stmt.stmt, 4);
    row.payload_hash = ColumnText(stmt.stmt, 5);
    row.ts_ms = ColumnInt64(stmt.stmt, 6);
    row.event_type = ColumnText(stmt.stmt, 7);
    row.run_id = ColumnTextOptional(stmt.stmt, 8);
    row.event_seq = ColumnInt64Optional(stmt.stmt, 9);
    row.summary = ColumnTextOptional(stmt.stmt, 10);
    return row;
  }

  bool StoreApi::CountLogEventIndexBySource(const std::string &source, int64_t *out,
                                            std::string *error) const
  {
    sqlite3 *db = DbOrError(db_, error);
    if (!db)
      return false;
    if (!EnsureLogIndexerTables(db, error))
      return false;
    if (!out)
    {
      if (error)
        *error = "out is null";
      return false;
    }
    *out = 0;

    const char *sql = "SELECT COUNT(*) FROM log_event_index WHERE source=?";
    ScopedStmt stmt;
    if (!Prepare(db, sql, &stmt.stmt, error))
    {
      return false;
    }
    sqlite3_bind_text(stmt.stmt, 1, source.c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.stmt);
    if (rc == SQLITE_ROW)
    {
      *out = ColumnInt64(stmt.stmt, 0);
      return true;
    }
    if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    return true;
  }

} // namespace aw::store
