# Workspace Maintenance

## Reindex logs
- IPC: `workspace.reindex` with `{ from_beginning: boolean }`.
- UI: Workspace > Runs > Reindex logs.
- Behavior: from_beginning resets `log_index_state.last_offset` to 0 and replays the log.

## Export/import bundle
- Export: `IntegritellentRunner.exe --export-workspace=DIR`
  - Writes `manifest.json` and `integritellent.db` to `DIR`.
  - Uses SQLite backup API (safe snapshot).
  - Copies `workspace/payloads` if it exists.
- Import: `IntegritellentRunner.exe --import-workspace=DIR`
  - Validates `manifest.json` and schema version.
  - Backs up the current workspace dir with a timestamp.
  - Restores `integritellent.db` and `payloads` if present.

## Selfcheck and repair
- Selfcheck: `IntegritellentRunner.exe --workspace-selfcheck`
  - Verifies migrations, seeds required schemas/views if missing.
  - Checks orphan blocks, dangling relations, log offsets, and view pagination.
- Repair: `IntegritellentRunner.exe --workspace-repair`
  - Re-seeds missing schemas/views (no overwrite).
  - Resets log offsets when files are truncated.
  - Removes dangling relations only when both ends are missing.
  - Reports remaining issues without deleting user blocks.

## Payload sidecars
- Optional payload files live under `workspace/payloads`.
- Bundles include payloads when present.
- No automatic deletion policy in this phase.
