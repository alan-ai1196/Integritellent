-- 004_blocks_position.sql
ALTER TABLE blocks ADD COLUMN position INTEGER NOT NULL DEFAULT 0;
CREATE INDEX IF NOT EXISTS idx_blocks_parent_position ON blocks(parent_id, position);
