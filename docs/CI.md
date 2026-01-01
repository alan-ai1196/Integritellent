# CI / E2E

## Local (match CI)

1) Start demo-site:

```powershell
pnpm -C apps/demo-site install
pnpm -C apps/demo-site dev:v1
```

2) Build native (Release):

```powershell
.\scripts\fetch_cef.ps1
.\scripts\configure.ps1
.\scripts\build.ps1 -Config Release
```

3) Run E2E runner:

```powershell
.\out\build\bin\Release\AgenticWorkspaceRunner.exe --run-e2e=demo --out-dir=.\out\e2e_runs
```

If the run fails, see `<run_root>/diagnostics/`.

## GitHub Actions

Workflow: `.github/workflows/e2e.yml`

- Builds `apps/ui` (Vite) and installs `apps/demo-site`
- Downloads CEF via `scripts/fetch_cef.ps1` (cached)
- Builds native `Release` with vcpkg
- Starts demo-site on `http://127.0.0.1:5174`
- Runs: `AgenticWorkspaceRunner.exe --run-e2e=demo --out-dir=out/e2e_runs`
- Uploads `out/e2e_runs` + demo-site logs as artifacts on failure
