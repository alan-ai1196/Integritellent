# IPC Contract vNext

Status: Active

This document summarizes the current runtime-facing contract names after the removal of the old `vnext.*` and legacy `agent.*` entry families.

## World graph/runtime queries

- `world.state.query`

Returns a query envelope whose `payload` contains:

- `ok`
- `contract_version`
- `workspace_id`
- `workspaces`
- `nodes`
- `edges`
- `folder_items`
- `legacy_mappings`

## World graph/runtime commands

- `world.action.apply`

Accepts an `action` object carrying the graph mutation request. Successful writes emit `world.action` audit/event entries through the shared envelope contract.

## World event polling

- `world.events.poll`

Returns event polling state with:

- `ok`
- `envelope_version`
- `subscription_id`
- `mode`
- `cursor`
- `next_cursor`
- `events`

## Agent query/command/event surfaces

- `agent.state.query`
- `agent.action.apply`
- `agent.events.poll`

`agent.state.query` reuses the same world-state payload shape inside the query envelope and adds agent metadata via envelope `meta`.

`agent.action.apply` reuses the same action shape as `world.action.apply`, but attributes actor/source to the agent runtime and emits `agent.action` audit entries plus `world.action` world events.

`agent.events.poll` exposes filtered polling over the shared audit/event stream for agent consumers.

## Shell surfaces retained

Some shell-only interaction methods remain explicitly shell-scoped rather than world-scoped:

- `shell.tabs.list`
- `shell.tabs.reorder`
- `shell.tabs.setActive`
- `shell.panes.reorderZ`
- `shell.panes.focus`

These are shell projection controls, not world-kernel truth.
