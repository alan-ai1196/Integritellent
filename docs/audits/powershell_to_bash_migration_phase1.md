# PowerShell to Bash/Preset Migration - Phase 1

Date: 2026-04-07
Repository: Integritellent
Branch: refactor/second-desktop-v1

## 1. What Changed in Phase 1

Phase 1 focused on safe consolidation, not aggressive rewrites:

- Bash is now the primary public entrypoint for configure/build/boundary/selfcheck/fetch.
- Configure/build wrappers were converted to preset-first behavior.
- Windows MSVC provisioning was isolated into a tiny helper (`scripts/windows_msvc_bootstrap.ps1`).
- A-class scripts were switched to Bash-first entry usage in CI/docs.
- `scripts/run.ps1` was deleted.
- Stale references to non-existent `check_no_legacy_api.ps1` were removed.
- CEF fetch metadata moved out of PowerShell constants into `scripts/cef_manifest.json`.

## 2. What Is Now Bash-first

Primary Bash entrypoints:

- `scripts/configure.sh` (preset-first)
- `scripts/build.sh` (preset-first)
- `scripts/check_boundaries.sh`
- `scripts/run_core_selfchecks.sh`
- `scripts/fetch_cef.sh` (thin wrapper over Python helper)

CI Bash-first changes:

- `.github/workflows/core-headless.yml`
  - configure/build/boundary/selfchecks now run through Bash scripts
  - Windows bootstraps MSVC env via `scripts/windows_msvc_bootstrap.ps1` first
- `.github/workflows/e2e.yml`
  - install/build UI, fetch CEF, configure/build, and boundary checks now use Bash-first path
  - CEF fetch now uses `scripts/fetch_cef.sh` + `scripts/fetch_cef.py`

Local entrypoint changes:

- `.vscode/tasks.json` selfcheck task now runs `scripts/run_core_selfchecks.sh` instead of PowerShell.

## 3. What Still Remains PowerShell-only (and why)

Kept PowerShell scripts:

- `scripts/package.ps1`
  - intentionally retained as Windows-specific packaging/smoke helper
  - still responsible for Windows portable package staging and smoke checks
  - now delegates native configure/build through Bash-first entrypoints

Compatibility shims (deprecated but retained for transition):

- `scripts/configure.ps1`
- `scripts/build.ps1`
- `scripts/check_boundaries.ps1`
- `scripts/run_core_selfchecks.ps1`
- `scripts/fetch_cef.ps1`

These are no longer primary entrypoints; they exist to reduce migration risk for existing local habits and scripts.

## 4. What Was Deleted

Deleted script:

- `scripts/run.ps1`

Removed stale references:

- stale references to non-existent `check_no_legacy_api.ps1`
- references to deleted `scripts/run.ps1` in active docs

## 5. What Still Needs Phase 2 / Phase 3

Phase 2 priorities:

- Further reduce PowerShell shim surface and move remaining callers to Bash/preset direct usage.
- Continue shrinking script-level policy duplication.
- Move selfcheck matrix ownership toward CTest presets.

Phase 3 priorities:

- Keep only strictly necessary Windows-specific helpers.
- Re-evaluate whether any compatibility shims can be removed.
- Continue packaging responsibility split toward build-system-native or helper-tool boundaries.

## 6. Updated Recommended Developer Workflows

Default no-shell lane:

```bash
bash ./scripts/configure.sh --preset ninja-release
bash ./scripts/build.sh --preset ninja-build-release
bash ./scripts/run_core_selfchecks.sh --runner-bin ./out/build-core/bin/Release/IntegritellentRunnerCore
```

Optional CEF lane:

```bash
bash ./scripts/fetch_cef.sh
bash ./scripts/configure.sh --preset ninja-release-cef
bash ./scripts/build.sh --preset ninja-build-release-cef
```

Windows note:

- If MSVC env is not preloaded, run `scripts/windows_msvc_bootstrap.ps1` before Bash configure/build.
- `scripts/package.ps1` remains the Windows-specific release/package helper.

## 7. CI Changes

`core-headless`:

- Switched to Bash-first configure/build/boundary/selfcheck on all OSes.
- Added explicit Windows MSVC bootstrap helper step.

`e2e`:

- Generic build/fetch/boundary flow switched to Bash-first.
- CEF cache key updated to include Python/Bash/manifest fetch sources.
- Packaging and many runtime selfcheck steps remain PowerShell where Windows-specific behavior is intentional.

## 8. Remaining Blockers / Risks

1. `scripts/package.ps1` remains the largest Windows-specific surface.
- This is intentional for Phase 1 due high regression risk of direct rewrite.

2. Compatibility shims still exist.
- They are now explicitly deprecated and should be reduced in later phases.

3. Windows bootstrap helper is still PowerShell.
- By design: helper scope is minimal and no longer owns configure/build truth.

4. Build/test ownership is not yet fully CMake-native.
- Configure/build is preset-first now, but selfcheck registration and packaging internals are still script-driven.
