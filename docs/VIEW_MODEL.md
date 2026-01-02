# View Model (v0.1)

Views describe how to present a schema (v0 supports table views only).

Format (canonical JSON, UTF-8, no whitespace):
- `view_version`: string, currently `"0.1"`.
- `view_id`: stable identifier (example: `"runs_all"`).
- `schema_id`: target schema id.
- `name`: human-friendly name.
- `type`: `"table"`.
- `columns`: array of property keys to display.
- `filters`: array of filter objects.
  - `op`: `"eq"` | `"contains"` | `"in"`.
  - `key`: property key.
  - `value`: JSON value for `eq`, string for `contains`, array for `in`.
- `sort`: `{ "key": "<property key>", "dir": "asc" | "desc" }`.
- `page_size`: integer default page size.

Pagination:
- Stable paging uses `updated_at` + `block_id` ordering.
- Cursor shape: `{ "updated_at": <ms>, "id": "<block_id>" }`.

Example (all runs):
```json
{"columns":["_title","_status","_origin","_url","_started_at","_ended_at"],"filters":[],"name":"All Runs","page_size":50,"schema_id":"runs","sort":{"dir":"desc","key":"_started_at"},"type":"table","view_id":"runs_all","view_version":"0.1"}
```

Example (failed runs):
```json
{"columns":["_title","_status","_origin","_url","_started_at","_ended_at"],"filters":[{"key":"_status","op":"eq","value":"FAILED"}],"name":"Failed Runs","page_size":50,"schema_id":"runs","sort":{"dir":"desc","key":"_started_at"},"type":"table","view_id":"runs_failed","view_version":"0.1"}
```
