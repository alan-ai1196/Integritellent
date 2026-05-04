# Release Packaging

## Direct Commands Without Wrappers

```powershell
./scripts/fetch_cef.ps1
cmake --workflow --preset ninja-workflow-release-cef
pnpm -C apps/ui install --frozen-lockfile
pnpm -C apps/ui build
python scripts/build_templates.py
cpack --preset ninja-package-release-cef
./scripts/package_smoke.ps1 -ZipPath out/packages/integritellent-v<version>-windows-x64-portable.zip
```

## Recommended PowerShell Wrappers

```powershell
./scripts/workflow.ps1 -Preset ninja-workflow-release-cef
./scripts/package.ps1 -Preset ninja-package-release-cef
./scripts/package_smoke.ps1 -ZipPath out/packages/integritellent-v<version>-windows-x64-portable.zip
```

## Expected Outputs

- `out/packages/integritellent-v<version>-windows-x64-portable.zip`
- `out/package-smoke/`

The portable package includes:
- `Integritellent.exe`
- `IntegritellentRunner.exe`
- UI assets from `apps/ui/dist`
- CEF runtime files copied from the build output
- `docs/` and `templates/`
- `README.txt`, `QUICKSTART.txt`, `VERSION`, `build_info.txt`

## Required Gates Before Release

- Release CEF workflow succeeds
- UI build succeeds
- Template archive build succeeds
- Core and CEF runner selfchecks pass
- Portable package smoke checks pass

## Manual Smoke Checklist

- App launches from portable zip
- Command Dock opens and can create a new pane
- `app://newtab` appears for default new pane flows
- Desktop camera pan/zoom works
- Environment manager route opens and CRUD is reachable
- Share export/import completes
- Support bundle export completes
