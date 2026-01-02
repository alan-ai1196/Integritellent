# Snapshot Model v0.1

Snapshot payloads are stored as canonical JSON (sorted keys, no whitespace). The
canonical JSON string is hashed with SHA-256 and recorded alongside the snapshot
block.

## Top-level fields

- `snapshot_version`: `"0.1"`
- `created_at_ms`: integer UNIX epoch milliseconds
- `kind`: `"manual"` | `"auto"`
- `reason`: `"manual_freeze"` | `"run_start"` | `"run_success"` | `"run_fail"` | `"rebuild_enter"` | `"rebuild_apply"`
- `workspace_id`: workspace root block id
- `layout`: layout JSON as used by the workspace UI (split ratios, panel assignments, active/focus ids)
- `web_states`: array of captured web panel states (visible panels only for v0)

## `web_states[]` fields

- `block_id`: panel/web identifier
- `url`: current URL
- `scroll_ratio`: number 0..1
- `scroll_y`: optional number (manual snapshot only, best-effort)
- `viewport_h`: optional number
- `content_h`: optional number
- `title`: optional string
- `captured_at_ms`: integer UNIX epoch milliseconds
- `errors`: optional array of strings (per-panel capture errors)

## Example

```json
{
  "snapshot_version": "0.1",
  "created_at_ms": 1735862400000,
  "kind": "manual",
  "reason": "manual_freeze",
  "workspace_id": "page_home",
  "layout": {
    "layout_version": "0.1",
    "split_ratio": 0.35,
    "panel_assignments": {
      "panel_web_main": "web_panel_main"
    },
    "active_panel_id": "panel_web_main",
    "focus_panel_id": "panel_web_main"
  },
  "web_states": [
    {
      "block_id": "web_panel_main",
      "url": "https://example.com",
      "scroll_ratio": 0.25,
      "scroll_y": 512,
      "viewport_h": 900,
      "content_h": 3200,
      "title": "Example Domain",
      "captured_at_ms": 1735862400123
    }
  ]
}
```
