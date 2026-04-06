# Integritellent (Windows)

Integritellent is a CEF + C++20 desktop application with a React/TypeScript UI and SQLite storage.
The current product baseline is **Second Desktop v1**: a camera-based infinite desktop with unified pane nodes, internal URL routes, environment isolation, share/import workflows, plugin surfaces, agent APIs, and audited actions.

## Current Product State

Implemented and verified in CI:
- Infinite desktop camera (WASD pan, drag pan, zoom-at-cursor, edge-aware hit testing)
- Unified pane/node graph model (pane/folder/edge)
- Internal + plugin + web URL routing (`app://`, `plugin://`, `http(s)://`)
- Default new pane flow via `app://newtab`
- Empty workspace bootstrap (auto-create a centered `app://newtab` pane)
- Pane lifecycle (`open`, `minimized`, `closed`) with icon restore flows
- Command Dock (strict prefix match, MRU sort, URL/search handling)
- Environment isolation through CEF `RequestContext`
- Share/import pipelines (`.integrishare` + template export/import)
- Storage governance + GC + degradation mode
- Quick Resume and snapshot pipelines
- Plugin system v1 and agent audit/replay APIs
- Collaboration v1 baseline

## Build (Windows)

Prerequisites:
- CMake >= 3.25.0
- Ninja
- vcpkg toolchain (`VCPKG_ROOT`)

```powershell
./scripts/fetch_cef.ps1
./scripts/configure.ps1 -BuildDir out/build
./scripts/build.ps1 -BuildDir out/build -Config Release
```

Alternative (preset workflow):

```powershell
cmake --workflow --preset ninja-workflow-release
```

## Run

```powershell
out/build/bin/Release/Integritellent.exe
```

## Key Selfchecks

```powershell
out/build/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
out/build/bin/Release/IntegritellentRunner.exe --desktop-camera-selfcheck --out-dir=out/selfcheck/desktop_camera
out/build/bin/Release/IntegritellentRunner.exe --desktop-perf-selfcheck --out-dir=out/selfcheck/desktop_perf
out/build/bin/Release/IntegritellentRunner.exe --native-lifecycle-selfcheck --out-dir=out/selfcheck/native_lifecycle
```

Additional CI gates include dock/newtab/env/share/storage/plugin/agent/collab/single-instance selfchecks.

## Packaging

```powershell
scripts/package.ps1 -Config Release
```

Output:
- `out/packages/Integritellent-v<version>-windows-x64/`
- `out/packages/integritellent-v<version>-windows-x64-portable.zip`

## Documentation Index

- `docs/CI.md` - CI and selfcheck gates
- `docs/RELEASE.md` - packaging and release checklist
- `docs/SHARE_TEMPLATE.md` - share formats and template payloads
- `docs/PLUGIN_SYSTEM.md` - plugin runtime contract
- `docs/architecture/second_desktop_v1.md` - architecture baseline
- `docs/architecture/ipc_vnext.md` - IPC contracts

## Notes

- `state.md` is local execution state and must never be committed.
- The workflow enforces boundary gates (`scripts/check_boundaries.ps1` on Windows, `scripts/check_boundaries.sh` on Linux/macOS) for architecture ownership and cross-platform constraints.
