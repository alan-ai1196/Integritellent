# Support Bundles

## Purpose

Support bundles collect actionable diagnostics while keeping sensitive data minimized by default.

## Export Path

Settings -> Support -> Export Support Bundle

Default output:
- `%APPDATA%\Integritellent\support_bundles\<timestamp>\integritellent-support.zip`

## Typical Bundle Contents

- `support_manifest.json`
- recent actions tail (`actions_tail.jsonl`)
- native logs
- selected selfcheck reports (if present)
- optional DB summary

Optional (explicitly enabled by user):
- workspace database
- full actions log
- snapshot payloads

## Privacy Defaults

- URL redaction enabled by default where supported
- Session credentials and browser secrets are not exported as plain artifacts
- Full DB export requires explicit confirmation
