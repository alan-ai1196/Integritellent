# CI / Selfchecks

## Local (match CI)

1) Build native (Release):

```powershell
.\scripts\fetch_cef.ps1
.\scripts\configure.ps1
.\scripts\build.ps1 -Config Release
```

2) Run runner selfcheck:

```powershell
.\out\build\bin\Release\IntegritellentRunner.exe --workspace-selfcheck --out-dir=.\out\e2e_runs\base
```

## GitHub Actions

Workflow: `.github/workflows/e2e.yml`

- Builds `apps/ui` (Vite)
- Downloads CEF via `scripts/fetch_cef.ps1` (cached)
- Builds native `Release` with vcpkg
- Runs runner selfchecks and uploads failure artifacts
