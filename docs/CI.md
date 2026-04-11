# CI and Selfchecks

## Primary Workflows

Default workflow: `.github/workflows/core-headless.yml`

Default lane highlights:
- Windows / macOS / Linux matrix
- `defaults.run.shell: pwsh` for every self-authored `run` step
- Direct `cmake --workflow --preset ninja-workflow-release`
- Direct `ctest` execution via `ninja-test-*` / `ninja-selfcheck-*` presets
- Inventory report via `scripts/check_boundaries.ps1`
- Core selfcheck artifacts emitted under `out/build-core/ctest-selfchecks`

Optional shell workflow: `.github/workflows/e2e.yml`

Optional shell lane highlights:
- Windows CEF lane
- UI build + native bridge tests
- `scripts/fetch_cef.ps1`
- Direct `cmake --workflow --preset ninja-workflow-release-cef`
- Targeted CEF runner selfchecks
- Direct `cpack --preset ninja-package-release-cef`
- Portable smoke validation via `scripts/package_smoke.ps1`

## Toolchain Baseline

- CMake >= 3.25.0
- Ninja generator only for shared presets and CI lanes
- PowerShell 7 (`pwsh`) on every runner
- vcpkg toolchain via `VCPKG_ROOT`

`CMakePresets.json` is the single source of truth for configure/build/test/package/workflow lanes. CI uses direct preset commands instead of wrapper-owned orchestration.

## Direct Commands Without Wrappers

```powershell
# Default core/headless lane
cmake --preset ninja-release
cmake --build --preset ninja-build-release
ctest --preset ninja-test-release
ctest --preset ninja-selfcheck-release
cmake --workflow --preset ninja-workflow-release

# Optional CEF shell lane
./scripts/fetch_cef.ps1
cmake --workflow --preset ninja-workflow-release-cef
cpack --preset ninja-package-release-cef

# Boundary inventory or ad hoc enforcement
./scripts/check_boundaries.ps1 -InventoryEngineCefLeakPaths -ReportPath out/engine_cef_leak_inventory.txt
./scripts/check_boundaries.ps1 -EnforcePathOwnershipRules
```

## Recommended PowerShell Wrappers

```powershell
./scripts/configure.ps1 -Preset ninja-release
./scripts/build.ps1 -Preset ninja-build-release
./scripts/test.ps1 -Preset ninja-test-release
./scripts/selfcheck.ps1 -Preset ninja-selfcheck-release
./scripts/workflow.ps1 -Preset ninja-workflow-release
./scripts/package.ps1 -Preset ninja-package-release-cef
```

These wrappers are thin convenience entrypoints only. They do not define matrix names, output roots, or CI orchestration.

## Selfchecks Covered in CI

Core/headless preset lane:
- `--headless-shell-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--collab-selfcheck`
- `--storage-gc-selfcheck`
- `--env-isolation-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`
- `--share-selfcheck`
- `--snapshot-selfcheck`
- `--contract-semantics-selfcheck`

CEF shell lane:
- `--workspace-selfcheck`
- `--node-migration-selfcheck`
- `--desktop-camera-selfcheck`
- `--desktop-perf-selfcheck`
- `--native-lifecycle-selfcheck`
- `--icon-state-selfcheck`
- `--dock-selfcheck`
- `--sidebar-absent-selfcheck`
- `--newtab-default-selfcheck`
- `--empty-workspace-auto-newtab-selfcheck`
- `--graph-link-spawn-selfcheck`
- `--livepane-selfcheck`
- `--quick-resume-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--agent-audit-selfcheck`
- `--single-instance-selfcheck`

## Artifact Policy

On failure, CI uploads the failing preset test outputs, targeted selfcheck directories, package smoke workspace, and the engine CEF leak inventory report.
