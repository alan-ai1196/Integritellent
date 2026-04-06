# Troubleshooting

## Logs and Diagnostics

Primary logs:
- `%APPDATA%\Integritellent\logs\Integritellent.log`
- `%APPDATA%\Integritellent\logs\IntegritellentRunner.log`
- `%APPDATA%\Integritellent\logs\actions.jsonl`

If UI behavior is unexpected, export a support bundle from Settings -> Support.

## Common Issues

### Build fails

- Confirm CEF artifacts exist (`bash ./scripts/fetch_cef.sh`)
- Re-run configure + release build
- Verify `VCPKG_ROOT` and toolchain setup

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

## Local Known Issue

`--livepane-selfcheck` can still exit non-zero locally while logging completion.
CI keeps dedicated artifact capture for follow-up root-cause analysis.
