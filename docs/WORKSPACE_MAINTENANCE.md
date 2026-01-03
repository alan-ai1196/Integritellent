# Workspace Maintenance

## Reindex logs
- IPC (recommended): `workspace.reindexLogs` with `{ from_beginning: boolean }`.
- IPC (legacy): `workspace.reindex` with `{ from_beginning: boolean }`.
- UI: Workspace > Runs > Reindex logs.
- Behavior: from_beginning resets `log_index_state.last_offset` to 0 and replays the log.
- Progress/diagnostics: `workspace.reindexLogs` returns `{ op_id }` immediately; poll
  `workspace.getOpStatus({ op_id })` for deterministic success/failed.

## Freeze snapshot (manual)
- IPC (recommended): `workspace.freezeNow` with optional `{ note: string }`.
- IPC (legacy): `workspace.createSnapshot` with optional `{ note: string }`.
- UI: Timeline > Freeze now.
- Progress/diagnostics: `workspace.freezeNow` returns `{ op_id }` immediately; poll
  `workspace.getOpStatus({ op_id })`. On success, the status `details` includes
  `snapshot_id`.

## Operation status
- IPC: `workspace.getOpStatus` with `{ op_id: string }`.
- Returns: `{ state, message, details, error_code, error, ... }`.
- Terminal states: `success`, `failed`.
- Logs: see `Integritellent.log` under the Logs dir printed at startup (AppData root).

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
  - Orphan semantics by type:
    - page: `parent_id` may be NULL (top-level page).
    - paragraph/code: `parent_id` must reference an existing block.
    - system blocks (run/rebuild/adapter/log_index/etc.): `parent_id` may be NULL; missing parent
      targets emit WARN (not FAIL).
  - WARNs for dangling relations and missing-parent system blocks, with recommended repair commands.
- Repair (report-only): `IntegritellentRunner.exe --workspace-repair`
  - Re-seeds missing schemas/views (no overwrite).
  - Resets log offsets when files are truncated.
  - Reports orphan blocks and dangling relations without deleting user blocks.
- Repair detach-dangling-relations (safe): `IntegritellentRunner.exe --workspace-repair --mode=detach-dangling-relations`
  - Deletes relations where `from_id` or `to_id` no longer exists (transactional).
  - Does not delete or modify blocks.
- Repair attach-orphans: `IntegritellentRunner.exe --workspace-repair --mode=attach-orphans`
  - Creates a `Lost+Found` page if needed.
  - Re-parents missing-parent blocks under `Lost+Found` (no deletion).
- Repair delete-orphans (explicit): `IntegritellentRunner.exe --workspace-repair --mode=delete-orphans`
  - Deletes only orphans with no children and no relations.
  - All other orphans are attached to `Lost+Found` (dangerous; not recommended).

## Lost+Found and system blocks
- Missing-parent blocks are attached to `Lost+Found` by repair modes.
- The Page editor renders non-paragraph/code blocks as read-only System block cards (with JSON view).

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
