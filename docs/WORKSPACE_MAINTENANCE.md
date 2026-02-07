# Workspace Maintenance

## Recommended Maintenance Commands

```powershell
# Full build gate
./scripts/build.ps1 -BuildDir out/build -Config Release

# Legacy symbol ban
./scripts/check_no_legacy_api.ps1

# Core data/layout checks
out/build/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
```

## Snapshot and Resume Validation

```powershell
out/build/bin/Release/IntegritellentRunner.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```

## Environment and Share Validation

```powershell
out/build/bin/Release/IntegritellentRunner.exe --env-isolation-selfcheck --out-dir=out/selfcheck/env
out/build/bin/Release/IntegritellentRunner.exe --share-selfcheck --out-dir=out/selfcheck/share
```

## Repair and Recovery Guidance

- Prefer deterministic runner checks before manual DB edits.
- Keep artifact outputs from failing selfchecks for root-cause analysis.
- Use support bundle export for reproducible bug reports.
- Do not bypass migration paths by patching tables directly in production workspaces.
