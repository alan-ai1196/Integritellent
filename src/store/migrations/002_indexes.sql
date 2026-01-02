-- 002_indexes.sql
CREATE INDEX IF NOT EXISTS idx_blocks_type_updated_at ON blocks(type, updated_at);
CREATE INDEX IF NOT EXISTS idx_relations_from_type ON relations(from_block_id, rel_type);
CREATE INDEX IF NOT EXISTS idx_relations_to_type ON relations(to_block_id, rel_type);
CREATE INDEX IF NOT EXISTS idx_properties_key ON properties(key);
