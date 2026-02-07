# Schema Model

Schema definitions describe typed workspace views used by non-canvas panels.

Typical schema fields:
- `schema_id`
- `name`
- `block_type`
- `title_key`
- `properties`

Property definition fields:
- `type` (`text`, `select`, `timestamp`, `json`, etc.)
- optional `options` list for enumerated values

Schemas are versioned and migrated through the same settings/storage governance discipline used elsewhere in the app.
