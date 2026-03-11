# Legacy Removal Checklist

This checklist tracks the removal of runtime legacy desktop APIs and dual-stack behavior.

## Runtime symbols to remove from core paths

- [x] `desktop.createTab`
- [x] `desktop.createPane`
- [x] `desktop.updateTab`
- [x] `desktop.updatePane`
- [x] `desktop.deleteTab`
- [x] `desktop.deletePane`
- [ ] `desktop.createPaneSnapshot` as a legacy-only special path if a vnext policy surface replaces it
- [x] `desktop.getState` as the primary UI state load path
- [x] `compat_mode = "dual-stack"` from `BuildVnextStateResponse`
- [ ] `TabRow` / `PaneRow` as runtime write-side truth carriers

## Current runtime callers identified in scan

### UI callers in `apps/ui/src/App.tsx`

- empty-workspace auto bootstrap
- popup/open-child-pane flows
- manual new-tab creation
- external open-url flow
- tab URL/title/resume-state updates
- pane note/layout persistence
- delete pane and delete tab flows
- pane creation for existing tabs

### Native legacy handlers in `src/app/cef/ipc_router.cc`

- `desktop.createTab`
- `desktop.updateTab`
- `desktop.deleteTab`
- `desktop.createPane`
- `desktop.updatePane`
- `desktop.deletePane`
- `desktop.getState`

## Cutoff rules

1. No new runtime code may call legacy desktop write APIs.
2. Migration-only code may read or translate legacy identifiers once, but may not remain in the live runtime write path.
3. No double-write behavior is allowed.
4. No compatibility adapter may pretend to preserve legacy writes after cutoff.
5. Documentation may mention historical APIs only in cutoff notes.

## Exit criteria per layer

### UI

- [x] `App.tsx` and extracted modules use graph actions/events instead of tab/pane CRUD writes.
- [x] UI bootstrapping derives from graph state and event streams rather than `desktop.getState` + graph hydration split.
- [x] Delete/create/update flows are graph-first and event-reconciled.

### Native

- [x] Legacy desktop write handlers fail closed or are removed.
- [ ] Capability handlers expose graph-oriented command/query/event surfaces.
- [x] Native event stream produces real subscription events instead of stubs.
- [x] `node.delete` defensively detaches live pane runtime state even if a caller skips an explicit `live.detach`.

### Store

- [ ] `DesktopNodeRow` / `DesktopEdgeRow` / `FolderItemRow` remain the only active topology write model.
- [ ] Legacy mapping tables, if retained, are migration-only.

### Runner / CI

- [x] legacy symbol inventory gate exists
- [x] legacy symbol hard-fail gate exists
- [ ] vnext invariants suite replaces legacy-vnext consistency suite after dual stack removal

## Allowed remnants after completion

- migration code required for upgrade from older workspaces
- historical cutoff notes in docs
- versioned schema notes explaining removal timing

Everything else should be deleted.
