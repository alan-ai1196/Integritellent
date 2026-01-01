# CI / E2E

## Local (match CI)

1) Install demo-site deps (runner will start it):

```powershell
pnpm -C apps/demo-site install
```

2) Build native (Release):

```powershell
.\scripts\fetch_cef.ps1
.\scripts\configure.ps1
.\scripts\build.ps1 -Config Release
```

3) Run E2E runner:

```powershell
.\out\build\bin\Release\IntegritellentRunner.exe --run-e2e=demo --start-demo-site --verify-actions --out-dir=.\out\e2e_runs
```

If the run fails, see `<run_root>/diagnostics/diagnostics.zip`.

## GitHub Actions

Workflow: `.github/workflows/e2e.yml`

- Builds `apps/ui` (Vite) and installs `apps/demo-site`
- Downloads CEF via `scripts/fetch_cef.ps1` (cached)
- Builds native `Release` with vcpkg
- Runs: `IntegritellentRunner.exe --run-e2e=demo --start-demo-site --out-dir=out/e2e_runs`
- Uploads `diagnostics.zip` on failure (falls back to raw logs if zip fails)
