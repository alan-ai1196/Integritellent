# Workspace Maintenance

## Reindex logs
- IPC: `workspace.reindex` with `{ from_beginning: boolean }`.
- UI: Workspace > Runs > Reindex logs.
- Behavior: from_beginning resets `log_index_state.last_offset` to 0 and replays the log.

## Indexer status
- IPC: `workspace.getIndexerStatus`.
- UI: Workspace > Indexer status panel (state, last index time, last offset, last error).
- States: `idle`, `running`, `error`.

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
- Repair (report-only): `IntegritellentRunner.exe --workspace-repair`
  - Re-seeds missing schemas/views (no overwrite).
  - Resets log offsets when files are truncated.
  - Removes dangling relations only when both ends are missing.
  - Reports remaining issues without deleting user blocks.
- Repair attach-orphans: `IntegritellentRunner.exe --workspace-repair --mode=attach-orphans`
  - Creates a `Lost+Found` page if needed.
  - Re-parents orphan blocks under `Lost+Found` (no deletion).
- Repair delete-orphans (explicit): `IntegritellentRunner.exe --workspace-repair --mode=delete-orphans`
  - Deletes only orphans with no children and no relations.
  - All other orphans are attached to `Lost+Found`.

## Verification commands
- Pages ordering: `IntegritellentRunner.exe --verify-pages`
  - Creates/loads "Selfcheck Pages Test", verifies child ordering + persistence.
  - Output: `VERIFY-PAGES PASS: ...` on success.
- Indexer daemon: `IntegritellentRunner.exe --verify-indexer-daemon`
  - Uses a local fixture log to verify tailing, partial-line handling, and idempotency.
  - Output: `VERIFY-INDEXER-DAEMON PASS: ...` on success.

## Payload sidecars
- Optional payload files live under `workspace/payloads`.
- Bundles include payloads when present.
- No automatic deletion policy in this phase.
