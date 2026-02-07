# CI and Selfchecks

## Primary Workflow

GitHub Actions workflow: `.github/workflows/e2e.yml`

Pipeline highlights:
- Build UI (`apps/ui`)
- Fetch/cache CEF
- Configure and build native Release
- Enforce legacy symbol gate (`scripts/check_no_legacy_api.ps1`)
- Run E2E runner flow and targeted selfchecks
- Upload diagnostics artifacts on failure

## Recommended Local Commands

```powershell
./scripts/configure.ps1 -BuildDir out/build
./scripts/build.ps1 -BuildDir out/build -Config Release
./scripts/check_no_legacy_api.ps1
```

## Selfchecks Covered in CI

Core:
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
