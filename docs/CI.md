# CI and Selfchecks

## Primary Workflows

Default workflow: `.github/workflows/core-headless.yml`

Default lane highlights:
- Windows / macOS / Linux matrix
- Ninja-only configure/build
- no fetched CEF
- `out/build-core`
- `IntegritellentRunnerCore`
- cross-platform delete semantic gate
- path ownership gate
- core archive independence gate
- core runner cross-platform path gate

Optional shell workflow: `.github/workflows/e2e.yml`

Optional shell lane highlights:
- Build UI (`apps/ui`)
- Fetch/cache CEF
- Configure and build the explicit CEF lane in `out/build-cef`
- Enforce boundary gates (`scripts/check_boundaries.ps1` on Windows, `scripts/check_boundaries.sh` on Linux/macOS)
- Run E2E runner flow and targeted selfchecks
- Upload diagnostics artifacts on failure

## Toolchain Baseline

- CMake >= 3.25.0
- Ninja generator only for shared presets and CI lanes
- vcpkg toolchain via `VCPKG_ROOT`

`CMakePresets.json` now includes `workflowPresets` (`ninja-workflow-*`) so local and CI configure/build orchestration stay aligned on one command graph.

## Recommended Local Commands

```powershell
# Default core/headless lane
./scripts/configure.ps1 -BuildDir out/build-core -Config Release
./scripts/build.ps1 -BuildDir out/build-core -Config Release

# Equivalent preset workflow
cmake --workflow --preset ninja-workflow-release

# Optional CEF shell lane
./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell
./scripts/build.ps1 -BuildDir out/build-cef -Config Release

./scripts/check_boundaries.ps1 -EnforcePathOwnershipRules
bash ./scripts/check_boundaries.sh --enforce-path-ownership
```

## Selfchecks Covered in CI

Core/headless default lane:
- `--headless-shell-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--storage-gc-selfcheck`
- `--env-isolation-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`

CEF shell lane:
- `--workspace-selfcheck`
- `--node-migration-selfcheck`
- `--desktop-camera-selfcheck`
- `--desktop-perf-selfcheck`
- `--native-lifecycle-selfcheck`

UX and routing:
- `--dock-selfcheck`
- `--sidebar-absent-selfcheck`
- `--newtab-default-selfcheck`
- `--empty-workspace-auto-newtab-selfcheck`
- `--graph-link-spawn-selfcheck`

Data and platform:
- `--env-isolation-selfcheck`
- `--storage-gc-selfcheck`
- `--snapshot-selfcheck`
- `--share-selfcheck`
- `--quick-resume-selfcheck`

Extension/runtime:
- `--plugin-selfcheck`
- `--agent-audit-selfcheck`
- `--collab-selfcheck`
- `--single-instance-selfcheck`

## Artifact Policy

On any failure, the workflow uploads the failing selfcheck output directory and diagnostics bundles.
This is required for rollback, audit, and resume workflows.
