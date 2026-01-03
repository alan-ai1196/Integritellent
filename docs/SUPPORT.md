# Support Bundles (Diagnostics)

## Overview

Support bundles collect logs and summaries for debugging while keeping user data safe by default.

Export from Settings -> Support -> Export Support Bundle.

## Defaults (safe-by-default)

- Do not include `integritellent.db`
- Include actions tail (last N lines)
- Redact URLs (remove query strings + hashes)

## Optional toggles

- Include DB (default OFF, with warning)
- Include full actions.jsonl (default OFF)
- Include snapshots (default OFF)
- Redact URLs (default ON)

## Output location

`%APPDATA%\Integritellent\support_bundles\YYYYMMDD-HHMMSS\integritellent-support.zip`

## Bundle contents

- `support_manifest.json` (build + export metadata)
- `actions_tail.jsonl` (last N action lines)
- `app_native.log` (native logs)
- `snapshot_selfcheck.txt` (if present)
- `db_summary.json` (counts only, no payloads)
- Optional: `integritellent.db` + `WARNING.txt` (only if explicitly enabled)

## Privacy and redaction

- URLs are sanitized if redaction is enabled.
- No cookies/localStorage/session tokens are exported.
- DB is only included when explicitly enabled.
