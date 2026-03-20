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

Accepts an `action` object carrying the graph mutation request and returns a command envelope.

The command envelope `payload` contains:

- `ok`
- `action`
- `result`
- `error_code` when the command fails
- `error` when the command fails

Successful writes emit `world.action` audit/event entries through the shared envelope contract, and the emitted event `causation_id` points back to the command envelope `message_id`.

## World event polling

- `world.events.poll`

Returns a query envelope whose `payload` contains:

- `ok`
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

`agent.action.apply` reuses the same action shape as `world.action.apply`, returns the same command-envelope payload shape, attributes actor/source to the agent runtime, and emits `agent.action` audit entries plus `world.action` world events.

`agent.events.poll` returns a query envelope whose `payload` exposes filtered polling over the shared audit/event stream for agent consumers.

## Capability plane surfaces

- `registry.listCapabilities`
- `registry.getCapability`
- `capability.invoke`
- `capability.query`

`registry.getCapability` returns a query envelope for a single capability descriptor.

`capability.invoke` returns a command envelope. The command payload contains:

- `ok`
- `capability_id`
- `input`
- `result`
- `error_code` when invocation fails
- `error` when invocation fails

`capability.query` returns a query envelope. The query payload contains:

- `ok`
- `capability_id`
- `input`
- `result`

Current builtin invocation coverage includes:

- `builtin.agent.state.query`
- `builtin.collab.peer.discover.query`
- `builtin.collab.session.state.query`
- `builtin.ui.settings.update`
- `builtin.agent.action.apply`
- `builtin.collab.session.host.start`
- `builtin.collab.session.pair`
- `builtin.collab.session.policy.set`
- `builtin.collab.env.access.request`
- `builtin.collab.event.push`
- `builtin.plugin.command.invoke`
- `builtin.plugin.settings.update`

Successful invocations emit `capability.invoked` audit events through the shared envelope contract.

## Collab command/query surfaces

- `collab.hostStart`
- `collab.lanDiscover`
- `collab.pair`
- `collab.getState`
- `collab.setSitePolicies`
- `collab.requestEnvAccess`
- `collab.pushEvent`

These collab entry points now return either command envelopes or query envelopes instead of raw `collab_version` blobs.

- `collab.hostStart`, `collab.pair`, `collab.setSitePolicies`, `collab.requestEnvAccess`, and `collab.pushEvent` return command envelopes.
- `collab.lanDiscover` and `collab.getState` return query envelopes.

Collab audit entries now store event envelopes under the `collab` channel so correlation/context/target metadata stays aligned with the rest of runtime.

## Shell surfaces retained

Some shell-only interaction methods remain explicitly shell-scoped rather than world-scoped:

- `shell.tabs.list`
- `shell.tabs.reorder`
- `shell.tabs.setActive`
- `shell.panes.reorderZ`
- `shell.panes.focus`

These are shell projection controls, not world-kernel truth.
