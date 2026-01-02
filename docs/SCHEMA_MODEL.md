# Schema Model (v0.1)

Schemas describe a block collection (by `blocks.type`) and the properties that
can appear on those blocks.

Format (canonical JSON, UTF-8, no whitespace):
- `schema_version`: string, currently `"0.1"`.
- `schema_id`: stable identifier (example: `"runs"`).
- `name`: human-friendly name.
- `block_type`: value for `blocks.type`.
- `title_key`: property key used as a display title.
- `properties`: object keyed by property key.
  - `type`: `"text"` | `"select"` | `"timestamp"` | `"json"`.
  - `options`: array of strings (select only).

Canonical rules:
- Keys sorted.
- No extra whitespace.
- UTF-8.
- Stable numeric formatting (no NaN/inf).
- Timestamps are unix milliseconds.

Example:
```json
{"block_type":"run","name":"Runs","properties":{"_ended_at":{"type":"timestamp"},"_error":{"type":"text"},"_origin":{"type":"text"},"_started_at":{"type":"timestamp"},"_status":{"options":["SUCCESS","FAILED","REBUILD"],"type":"select"},"_title":{"type":"text"},"_url":{"type":"text"}},"schema_id":"runs","schema_version":"0.1","title_key":"_title"}
```
