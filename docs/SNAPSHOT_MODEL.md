# Snapshot Model

Integritellent snapshot flows include:
- workspace snapshots
- pane snapshots
- quick resume assets (per pane)

Snapshot records should include:
- snapshot identity and timestamps
- scope metadata (workspace or pane)
- payload references
- hash/digest metadata where applicable

Snapshot export/import integration is covered by share/selfcheck gates.
Use runner checks to verify end-to-end behavior:

```bash
bash ./scripts/fetch_cef.sh
bash ./scripts/configure.sh --preset ninja-release-cef
bash ./scripts/build.sh --preset ninja-build-release-cef
out/build-core/bin/Release/IntegritellentRunnerCore.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build-cef/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```
