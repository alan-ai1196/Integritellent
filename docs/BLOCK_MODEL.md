# Block Model

Integritellent still uses a block/property data layer for workspace-centric views (runs, logs, schema-driven panels).

## Core Tables

- `blocks` (hierarchical entities)
- `properties` (typed property payloads)

Common block fields:
- `id`
- `type`
- `parent_id` (nullable)
- `position`
- `created_at_ms`
- `updated_at_ms`

Property row shape:
- `block_id`
- `key`
- `value_type`
- `value_json`

## Canonical Data Rules

- UTF-8 text
- Stable key ordering for serialized JSON payloads
- No NaN/Infinity payload values
- Deterministic timestamp encoding (unix ms)

## Relationship to Second Desktop

Second Desktop v1 desktop entities are modeled in dedicated graph tables (`desktop_nodes`, `desktop_edges`, folder bindings).
The block model remains active for schema-driven workspace data and diagnostics views.
