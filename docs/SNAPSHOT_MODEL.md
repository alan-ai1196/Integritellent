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

```powershell
./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell
./scripts/build.ps1 -BuildDir out/build-cef -Config Release
out/build-cef/bin/Release/IntegritellentRunner.exe --snapshot-selfcheck --out-dir=out/selfcheck/snapshot
out/build-cef/bin/Release/IntegritellentRunner.exe --quick-resume-selfcheck --out-dir=out/selfcheck/quick_resume
```
