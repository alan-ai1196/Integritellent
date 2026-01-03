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

## Manual validation checklist

- Extract the portable zip on a clean machine.
- Launch `Integritellent.exe` and confirm the UI loads.
- Verify About information matches the build metadata.
- Export a support bundle and confirm redacted URLs.
- Import a template (Share v0) and open the entry page.
