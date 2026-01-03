# Plugin System v0.1 (Planning Only)

This document defines the planned plugin contract and host integration. v0 does not ship a runtime.

## plugin.json contract (draft)

```json
{
  "id": "com.example.my-plugin",
  "name": "My Plugin",
  "version": "0.1.0",
  "api_version": "0.1",
  "entry_js": "dist/index.js",
  "entry_css": "dist/styles.css",
  "contributes": {
    "routes": ["main"],
    "views": ["my_view"],
    "commands": ["my_command"]
  },
  "permissions": ["workspace.read"]
}
```

## Routing design

- Host exposes `app://plugins/<plugin_id>/` to serve plugin assets.
- UI opens plugins in an iframe routed under `app://plugins/...`.
- Each plugin is isolated by origin and sandbox settings.

## iframe sandbox + postMessage bridge

- Sandbox flags: `allow-scripts`, `allow-same-origin` (no top navigation).
- Host injects a small bridge that negotiates API version.
- Communication uses `postMessage` with explicit origin checks.

## Host API whitelist (v0.1 draft)

- `plugins.list`
- `plugins.open`
- `workspace.queryView`
- `workspace.getBlock`
- `ui.openPage`

## v0.1 acceptance gates

- `plugins.list` returns installed plugins.
- UI can open a plugin route in an iframe.
- Plugin can call `workspace.queryView` via the host API.
