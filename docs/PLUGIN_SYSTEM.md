# Plugin System v1

## Runtime Status

Plugin runtime is enabled in v1 and integrated with:
- Command Dock command contributions
- Plugin pane routes (`plugin://<pluginId>/<route...>`)
- Plugin settings schema storage and migration path
- Toolbar/context menu contributions (including pane context)

## Plugin Manifest Essentials

Each plugin should declare:
- `plugin_id` (lowercase, recommended reverse-DNS style)
- `name`, `version`
- `commands[]`
- `panes[]`
- optional `settings_schema`
- optional toolbar/context menu items

## Route Contract

- `plugin://<pluginId>/<route...>?<query>#<hash>`
- `query` parsed through URLSearchParams
- `hash` is UI state only
- no sensitive payload blobs in URL

## Safety and Isolation

- Plugin state is separated in plugin storage domains
- Plugin pane rendering goes through host routing boundaries
- Host-managed command/menu bridges remain auditable

## Verification

Runner gate:
- `IntegritellentRunnerCore.exe --plugin-selfcheck --out-dir=<dir>`

Expected checks include command visibility, pane route open, and settings read/write.
