# Release Packaging (v0)

## Local packaging

1. Ensure CEF is fetched and the Release build is available:
   - `scripts/configure.ps1 -BuildDir out/build`
   - `scripts/build.ps1 -BuildDir out/build -Config Release`
2. Build the UI if `apps/ui/dist` is missing:
   - `pnpm -C apps/ui install --frozen-lockfile`
   - `pnpm -C apps/ui build`
3. Build templates (if missing):
   - `python scripts/build_templates.py`
4. Package:
   - `scripts/package.ps1 -Config Release`

Outputs are written under `out/packages/`:
- `Integritellent-v<version>-windows-x64/`
- `integritellent-v<version>-windows-x64-portable.zip`

## CI artifacts

The Windows CI workflow publishes:
- `integritellent-portable.zip` (portable package)
- Share selfcheck artifacts on failure (manifest/zip/README/share_card)
- Quick Resume + Single-instance selfcheck artifacts on failure

## Required gates (Release)

- Build: `scripts/build.ps1 -BuildDir out/build -Config Release`
- UI build: `pnpm -C apps/ui build`
- E2E demo: `IntegritellentRunner.exe --run-e2e=demo --start-demo-site --verify-actions`
- Selfchecks:
  - `--snapshot-selfcheck`
  - `--share-selfcheck`
  - `--livepane-selfcheck`
  - `--quick-resume-selfcheck`
  - `--single-instance-selfcheck`
- Packaging smoke: `scripts/package.ps1 -Config Release`

## Manual validation checklist

- Extract the portable zip on a clean machine.
- Launch `Integritellent.exe` and confirm the UI loads.
- Verify About information matches the build metadata.
- Create a workspace, add pane nodes, and confirm Offline Preview works with network off.
- Confirm only one live pane can load at a time; switching panes detaches the previous live view.
- Export a support bundle and confirm redacted URLs.
- Export/import a template with privacy defaults OFF and verify URL redaction.
