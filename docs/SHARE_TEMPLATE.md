# Workbench Template (v0)

## Overview

Templates export and import Workbench canvas state. Current share layout keeps a legacy
`tabs` + `panes` payload for backward compatibility. Exports are privacy-safe by
default: URLs, scroll, screenshots, and MHTML are excluded unless the user explicitly enables
them. Import always creates a new workspace in v0.

## Zip contents

The primary artifact is `<name>.integritellent-template.zip` with:

- `manifest.json` (canonical JSON metadata)
- `layout.json` (legacy-compatible tabs + panes layout payload)
- `offline/` (optional, only if include_screenshot and/or include_mhtml is enabled)
  - `<tab_id>.png`
  - `<tab_id>.mhtml`

Additional files written alongside the zip:

- `README_share.md` (human instructions)
- `share_card.txt` (short share message)

## manifest.json (example)

```json
{
  "template_version": "0.2",
  "layout_version": "workbench_v0",
  "created_at_ms": 1730000000000,
  "app_version": "0.0.0",
  "commit": "abc1234",
  "name": "Getting Started",
  "description": "Start here with the core workflow.",
  "workspace_name": "Getting Started",
  "tab_count": 2,
  "pane_count": 2,
  "included": {
    "urls": false,
    "scroll": false,
    "screenshot": false,
    "mhtml": false
  },
  "safety": {
    "url_sanitized": true,
    "query_hash_removed": true
  }
}
```

## layout.json (shape)

```json
{
  "layout_version": "workbench_v0",
  "exported_at_ms": 1730000000000,
  "workspace": {
    "name": "My Workspace",
    "layout_version": "workbench_v0",
    "ui_prefs": {}
  },
  "tabs": [
    {
      "tab_id": "uuid",
      "title_last": "Start Here",
      "color": "#f97316",
      "position": 0,
      "resume_state": "unloaded",
      "url_last": "https://example.com",
      "last_scroll": {"y": 1200, "ratio": 0.3, "ts_utc": "2025-01-01T00:00:00.000Z"},
      "offline_artifacts": {
        "mhtml_relpath": "offline/<tab_id>.mhtml",
        "screenshot_relpath": "offline/<tab_id>.png"
      }
    }
  ],
  "panes": [
    {
      "pane_id": "uuid",
      "tab_id": "uuid",
      "x": 40,
      "y": 40,
      "w": 420,
      "h": 280,
      "z_index": 1,
      "is_focused": true
    }
  ]
}
```

Fields such as `url_last`, `last_scroll`, and `offline_artifacts` are only present when the
corresponding export toggles are enabled.

## Safety rules

- URL sanitization is applied when URLs are included (query strings and hashes removed).
- Offline artifacts are optional and only included when explicitly enabled.
- Import validates zip entries and rejects path traversal.

## Import behavior

- Import always creates a new workspace (no merge in v0).
- Offline artifacts are copied into the new workspace using new node-aligned IDs.
- No live sessions, cookies, or storage are included.
