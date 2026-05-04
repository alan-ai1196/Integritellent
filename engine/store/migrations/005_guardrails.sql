-- 005_guardrails.sql
CREATE INDEX IF NOT EXISTS idx_properties_block_key ON properties(block_id, key);
CREATE INDEX IF NOT EXISTS idx_log_event_index_file_offset ON log_event_index(file_path, file_offset);
