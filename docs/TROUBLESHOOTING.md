# Troubleshooting

## Logs and Diagnostics

Primary logs:
- `%APPDATA%\Integritellent\logs\Integritellent.log`
- `%APPDATA%\Integritellent\logs\IntegritellentRunner.log`
- `%APPDATA%\Integritellent\logs\actions.jsonl`

If UI behavior is unexpected, export a support bundle from Settings -> Support.

## Common Issues

### Build fails

- Confirm `VCPKG_ROOT` points to your vcpkg checkout.
- Re-run `cmake --workflow --preset ninja-workflow-release`.
- On Windows direct commands, ensure MSVC environment is loaded first. The convenience wrappers can bootstrap that automatically.

### CEF shell lane fails

- Confirm CEF artifacts exist with `./scripts/fetch_cef.ps1`.
- Re-run `cmake --workflow --preset ninja-workflow-release-cef`.
- Rebuild template archives before packaging with `python scripts/build_templates.py`.

### Dock/new pane flow looks wrong

- Run `--dock-selfcheck`
- Run `--newtab-default-selfcheck`
- Run `--empty-workspace-auto-newtab-selfcheck`

### Camera interaction regressions

- Run `--desktop-camera-selfcheck`
- Run `--desktop-perf-selfcheck`
- Verify no stale custom CSS/overlays are interfering with pointer events

### Environment isolation regressions

- Run `--env-isolation-selfcheck`
- Verify panes are bound to intended environment IDs

### Storage/GC behavior

- Run `--storage-gc-selfcheck`
- Check quota settings and degradation status in Settings

### Plugin/Agent/Collab issues

- Run `--plugin-selfcheck`
- Run `--agent-audit-selfcheck`
- Run `--collab-selfcheck`

## Known Issues

### Intermittent crash at startup (browser process)

On some machines the browser process intermittently dies within ~50 ms of
"Workspace DB migration 12 applied", before the window appears. Observed on
roughly half of launches on an NVIDIA + Windows 11 workstation; simply
relaunching succeeds.

Diagnosis notes (2026-07-26):

- WER records exception `0x80000003` (a Chromium CHECK) in `libcef.dll`.
- `cef_cache/chrome_debug.log` alternates between two CHECKs at the same
  AddRef site: `cef_ref_counted.h:228 Check failed: !in_dtor_.` and
  `:229 Check failed: !needs_adopt_ref_.` — refcount state torn while the
  UI thread is inside Chrome profile initialization (the FATAL lands on the
  same thread that logs the `account_consistency_mode_manager` warning).
- Reproduced identically on commit `94d97fc` (pre-refactor baseline), so it
  predates the 2026-07 cleanup series; a fresh `APPDATA` does not avoid it.
- The GPU subprocess separately exits with the same `0x80000003` on every
  launch on this hardware and Chromium falls back to software compositing
  (`GPU process exited unexpectedly` ×3); the app remains usable.

Follow-up requires a native stack (WinDbg/cdb or WER LocalDumps, both need
an admin install). Until then treat a silent instant exit as this issue and
relaunch.

### First live attach can fail once per new environment

Creating the first browser in a freshly created environment profile can log
`live.attach failed: CreateBrowserSync failed` once; the UI's next attach a
few milliseconds later succeeds. Chrome-style profile creation is
asynchronous under the hood, so the first synchronous create can lose the
race. Harmless, but worth knowing when reading IPC logs.

### `--livepane-selfcheck` local flake

`--livepane-selfcheck` can still exit non-zero locally while logging completion.
CI keeps dedicated artifact capture for follow-up root-cause analysis.
