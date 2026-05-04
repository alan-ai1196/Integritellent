-- 009_unified_nodes.sql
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
