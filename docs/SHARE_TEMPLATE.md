# Share Template (Safe) v0

## Overview

Share Template is a safe-by-default export/import format for sharing schemas, views, and pages.
It excludes runs, snapshots, logs, payloads, and any session data.

## Output contract

Export creates three artifacts in the chosen folder:

1. `<name>.integritellent-template.zip` (primary artifact)
2. `README_share.md` (human-readable instructions)
3. `share_card.txt` (short message for IM/email)

The zip contains:
- `manifest.json` (canonical JSON)
- `template.db` (SQLite DB with whitelisted tables only)
- `adapters/` (optional, JSON specs only)

## manifest.json (example)

```json
{
  "template_version": "0.1",
  "created_at_ms": 1730000000000,
  "app_version": "0.0.0",
  "commit": "abc1234",
  "name": "Getting Started",
  "description": "Start here with the core workflow.",
  "entry_page_id": "page_home",
  "included": {
    "schemas": true,
    "views": true,
    "pages": true,
    "adapters": false,
    "runs": false,
    "rebuilds": false,
    "log_events": false,
    "snapshots": false,
    "payloads": false
  },
  "safety": {
    "url_sanitized": true,
    "query_hash_removed": true,
    "sensitive_domain_warnings": [],
    "token_scan_findings": []
  }
}
```

## Data included

- Schemas and views (all current definitions)
- Pages/notes (block types: page, paragraph, code)
- Optional adapter JSON specs (if adapters exist as files)

## Data excluded

- Runs, rebuilds, log_event blocks
- Snapshots or timeline state
- Actions logs or diagnostics
- Payloads, caches, or captured web content
- Cookies/localStorage/session tokens/credentials

## template.db whitelist

Only these tables are written:

- `schema_version`
- `blocks`
- `properties`
- `relations`
- `schemas`
- `views`

## Safety rules (mandatory)

- URL sanitization is always on (query strings and hashes removed).
- Sensitive domain scan records warnings but does not block export.
- Token/cookie keyword scan records findings but does not block export.

## Import behavior

- Import always creates a new workspace (no merge in v0).
- The entry page (`entry_page_id`) opens after import.
- A banner reminds that sessions are not included and URLs are sanitized.
