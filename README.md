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

## Prerequisites

- CMake >= 3.25.0
- Ninja
- PowerShell 7 (`pwsh`)
- vcpkg toolchain root exposed as `VCPKG_ROOT`
- On Windows direct `cmake` commands assume a Developer PowerShell / MSVC environment; wrapper scripts can bootstrap MSVC automatically

## Direct Commands Without Wrappers

```powershell
# Default core/headless lane
cmake --preset ninja-release
cmake --build --preset ninja-build-release
ctest --preset ninja-test-release
ctest --preset ninja-selfcheck-release
cmake --workflow --preset ninja-workflow-release
```

Optional CEF shell lane:

```powershell
./scripts/fetch_cef.ps1
cmake --workflow --preset ninja-workflow-release-cef
```

Windows portable package:

```powershell
pnpm -C apps/ui install --frozen-lockfile
pnpm -C apps/ui build
python scripts/build_templates.py
cpack --preset ninja-package-release-cef
./scripts/package_smoke.ps1 -ZipPath out/packages/integritellent-v<version>-windows-x64-portable.zip
```

## Recommended PowerShell Wrappers

The wrapper layer is convenience-only. Every wrapper prints the canonical command it runs and resolves the repository root from any current working directory.

```powershell
./scripts/configure.ps1 -Preset ninja-release
./scripts/build.ps1 -Preset ninja-build-release
./scripts/test.ps1 -Preset ninja-test-release
./scripts/selfcheck.ps1 -Preset ninja-selfcheck-release
./scripts/workflow.ps1 -Preset ninja-workflow-release
./scripts/package.ps1 -Preset ninja-package-release-cef
```

## Run

```powershell
out/build-cef/bin/Release/Integritellent.exe
```

## Key Selfchecks

```powershell
out/build-cef/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build-cef/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
out/build-cef/bin/Release/IntegritellentRunner.exe --desktop-camera-selfcheck --out-dir=out/selfcheck/desktop_camera
out/build-cef/bin/Release/IntegritellentRunner.exe --desktop-perf-selfcheck --out-dir=out/selfcheck/desktop_perf
out/build-cef/bin/Release/IntegritellentRunner.exe --native-lifecycle-selfcheck --out-dir=out/selfcheck/native_lifecycle
```

Additional CI gates include dock/newtab/env/share/storage/plugin/agent/collab/single-instance selfchecks.

## Packaging Output

- `out/packages/integritellent-v<version>-windows-x64-portable.zip`
- `out/package-smoke/` after `scripts/package_smoke.ps1`

## Documentation Index

- `docs/CI.md` - CI and selfcheck gates
- `docs/RELEASE.md` - packaging and release checklist
- `docs/SHARE_TEMPLATE.md` - share formats and template payloads
- `docs/PLUGIN_SYSTEM.md` - plugin runtime contract
- `docs/architecture/second_desktop_v1.md` - architecture baseline
- `docs/architecture/ipc_vnext.md` - IPC contracts

## Notes

- `state.md` is local execution state and must never be committed.
- Boundary enforcement now runs from CTest presets and PowerShell CI steps. The inventory report still comes from `scripts/check_boundaries.ps1`.
