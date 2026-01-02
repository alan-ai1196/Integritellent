-- 001_init.sql
CREATE TABLE IF NOT EXISTS schema_version (
  version INTEGER PRIMARY KEY,
  applied_at INTEGER NOT NULL
);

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
