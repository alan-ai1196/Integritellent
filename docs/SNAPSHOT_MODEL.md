# Snapshot Model

**Status**: Supplemental model note  
**Source of Truth Inputs**:
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/contracts/structured-data-authority.md`

Integritellent snapshot flows include:
- workspace snapshots
- pane snapshots
- quick resume assets (per pane)

Snapshot semantics remain distinct from graph-asset lineage and template promotion.
This document covers snapshot-specific concerns only.

Snapshot records should include:
- snapshot identity and timestamps
- scope metadata (workspace or pane)
- payload references
- hash/digest metadata where applicable

Snapshot export/import integration is covered by share/selfcheck gates.
Use runner checks to verify end-to-end behavior:

```powershell
./scripts/fetch_cef.ps1
cmake --workflow --preset ninja-workflow-release-cef
out/build-core/bin/Release/IntegritellentRunnerCore.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build-cef/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```
