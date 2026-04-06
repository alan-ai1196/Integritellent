# Release Packaging

## Build and Package

```powershell
# Packaging is a shell-on Windows lane.
./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell
./scripts/build.ps1 -BuildDir out/build-cef -Config Release
pnpm -C apps/ui install --frozen-lockfile
pnpm -C apps/ui build
python scripts/build_templates.py
./scripts/package.ps1 -BuildDir out/build-cef -Config Release -OutDir out/packages
```

## Expected Outputs

- `out/packages/Integritellent-v<version>-windows-x64/`
- `out/packages/integritellent-v<version>-windows-x64-portable.zip`

The staged package includes:
- `Integritellent.exe`
- `IntegritellentRunner.exe`
- UI assets
- CEF runtime files
- shared runtime support DLLs staged from `out/build-cef/bin/<config>` and `out/build-cef/vcpkg_installed/x64-windows/bin`
- `docs/` and `templates/`
- `README.txt`, `QUICKSTART.txt`, `VERSION`, `build_info.txt`

## Required Gates Before Release

- Release build succeeds
- UI typecheck/build succeeds
- Legacy API gate passes
- Runner selfchecks pass (same set as CI workflow)
- Packaging smoke checks pass

## Manual Smoke Checklist

- App launches from portable zip
- Command Dock opens and can create a new pane
- `app://newtab` appears for default new pane flows
- Desktop camera pan/zoom works
- Environment manager route opens and CRUD is reachable
- Share export/import completes
- Support bundle export completes
