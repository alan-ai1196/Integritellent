# View Model

Views define how schema-backed workspace data is presented (table/timeline style surfaces).

Typical view fields:
- `view_id`
- `schema_id`
- `type`
- `columns`
- `filters`
- `sort`
- `page_size`

Pagination should remain deterministic (stable cursor ordering).

These views complement, but do not replace, the desktop node graph used by Second Desktop canvas rendering.
