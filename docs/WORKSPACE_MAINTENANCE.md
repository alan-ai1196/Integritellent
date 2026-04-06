# Workspace Maintenance

## Recommended Maintenance Commands

```powershell
# Default core/headless build gate
./scripts/configure.ps1 -BuildDir out/build-core -Config Release
./scripts/build.ps1 -BuildDir out/build-core -Config Release

# Boundary checks
./scripts/check_boundaries.ps1 -EnforcePathOwnershipRules
./scripts/check_boundaries.ps1 -EnforceCrossPlatformDeleteSemantics
bash ./scripts/check_boundaries.sh --enforce-path-ownership
bash ./scripts/check_boundaries.sh --enforce-cross-platform-delete-semantics

# Core data/layout checks
out/build-core/bin/Release/IntegritellentRunnerCore.exe --plugin-selfcheck --out-dir=out/selfcheck/plugin
out/build-core/bin/Release/IntegritellentRunnerCore.exe --capability-registry-selfcheck --out-dir=out/selfcheck/capability
out/build-core/bin/Release/IntegritellentRunnerCore.exe --policy-decision-selfcheck --out-dir=out/selfcheck/policy
out/build-core/bin/Release/IntegritellentRunnerCore.exe --storage-gc-selfcheck --out-dir=out/selfcheck/storage_gc
out/build-core/bin/Release/IntegritellentRunnerCore.exe --env-isolation-selfcheck --out-dir=out/selfcheck/env
```

## Shell-Specific Workspace Validation

```powershell
./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell
./scripts/build.ps1 -BuildDir out/build-cef -Config Release
out/build-cef/bin/Release/IntegritellentRunner.exe --workspace-selfcheck --out-dir=out/selfcheck/workspace
out/build-cef/bin/Release/IntegritellentRunner.exe --node-migration-selfcheck --out-dir=out/selfcheck/node_migration
```

## Snapshot and Resume Validation

```powershell
out/build-cef/bin/Release/IntegritellentRunner.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build-cef/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```

## Environment and Share Validation

```powershell
out/build-core/bin/Release/IntegritellentRunnerCore.exe --env-isolation-selfcheck --out-dir=out/selfcheck/env
out/build-cef/bin/Release/IntegritellentRunner.exe --share-selfcheck --out-dir=out/selfcheck/share
```

## Repair and Recovery Guidance

- Prefer deterministic runner checks before manual DB edits.
- Keep artifact outputs from failing selfchecks for root-cause analysis.
- Use support bundle export for reproducible bug reports.
- Do not bypass migration paths by patching tables directly in production workspaces.
