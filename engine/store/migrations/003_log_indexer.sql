-- 003_log_indexer.sql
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
