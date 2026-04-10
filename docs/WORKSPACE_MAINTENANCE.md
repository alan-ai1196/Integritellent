# Workspace Maintenance

## Direct Commands Without Wrappers

```powershell
# Default core/headless build gate
cmake --workflow --preset ninja-workflow-release

# Boundary checks
./scripts/check_boundaries.ps1 -EnforcePathOwnershipRules
./scripts/check_boundaries.ps1 -EnforceCrossPlatformDeleteSemantics

# Core data/layout checks
ctest --preset ninja-selfcheck-release
```

## Recommended PowerShell Wrappers

```powershell
./scripts/workflow.ps1 -Preset ninja-workflow-release
./scripts/selfcheck.ps1 -Preset ninja-selfcheck-release
```

## Shell-Specific Workspace Validation

```powershell
./scripts/fetch_cef.ps1
cmake --workflow --preset ninja-workflow-release-cef
out/build-cef/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build-cef/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
```

## Snapshot and Resume Validation

```powershell
out/build-core/bin/Release/IntegritellentRunnerCore.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build-cef/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```

## Environment and Share Validation

```powershell
out/build-core/bin/Release/IntegritellentRunnerCore.exe --env-isolation-selfcheck --out-dir=out/selfcheck/env
out/build-core/bin/Release/IntegritellentRunnerCore.exe --share-selfcheck --out-dir=out/selfcheck/share
```

## Repair and Recovery Guidance

- Prefer deterministic runner checks before manual DB edits.
- Keep artifact outputs from failing selfchecks for root-cause analysis.
- Use support bundle export for reproducible bug reports.
- Do not bypass migration paths by patching tables directly in production workspaces.
