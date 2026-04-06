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

## Build (Bash-first)

Prerequisites:
- CMake >= 3.25.0
- Ninja
- vcpkg toolchain (`VCPKG_ROOT`)

```bash
# default no-shell lane
bash ./scripts/configure.sh --preset ninja-release
bash ./scripts/build.sh --preset ninja-build-release
```

Optional CEF shell lane:

```bash
bash ./scripts/fetch_cef.sh
bash ./scripts/configure.sh --preset ninja-release-cef
bash ./scripts/build.sh --preset ninja-build-release-cef
```

Windows bootstrap note:

- On Windows, when `cl.exe` is not already available, use the tiny helper to load MSVC env before Bash commands.
- Compatibility shims (`scripts/configure.ps1`, `scripts/build.ps1`) still exist, but Bash is the primary public entrypoint.

Alternative direct preset workflow:

```bash
cmake --workflow --preset ninja-workflow-release
```

## Run

```bash
out/build-cef/bin/Release/Integritellent.exe
```

## Key Selfchecks

```bash
out/build-cef/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build-cef/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
out/build-cef/bin/Release/IntegritellentRunner.exe --desktop-camera-selfcheck --out-dir=out/selfcheck/desktop_camera
out/build-cef/bin/Release/IntegritellentRunner.exe --desktop-perf-selfcheck --out-dir=out/selfcheck/desktop_perf
out/build-cef/bin/Release/IntegritellentRunner.exe --native-lifecycle-selfcheck --out-dir=out/selfcheck/native_lifecycle
```

Additional CI gates include dock/newtab/env/share/storage/plugin/agent/collab/single-instance selfchecks.

## Packaging

```powershell
scripts/package.ps1 -Config Release
```

`scripts/package.ps1` is a Windows-specific packaging/smoke helper and not the default build workflow entrypoint.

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
- The workflow enforces boundary gates through `scripts/check_boundaries.sh` on all platforms.
