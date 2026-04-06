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
