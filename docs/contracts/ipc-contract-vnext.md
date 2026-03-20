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

## Agent surfaces retained

No direct `agent.*` execution entrypoints remain in the active runtime contract summary.

Active agent command/query execution now flows through capability-plane surfaces instead of direct `agent.state.query`, `agent.action.apply`, `agent.events.poll`, `agent.replayActions`, or `agent.configureAudit` entrypoints.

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
- `builtin.agent.events.query`
- `builtin.agent.actions.replay`
- `builtin.agent.audit.configure`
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

## Collab surfaces retained

No direct `collab.*` execution entrypoints remain in the active runtime contract summary.

Collab command/query execution now flows through capability-plane surfaces. Collab audit entries continue to store event envelopes under the `collab` channel so correlation/context/target metadata stays aligned with the rest of runtime.

## Shell surfaces retained

Some shell-only interaction methods remain explicitly shell-scoped rather than world-scoped:

- `shell.tabs.list`
- `shell.tabs.reorder`
- `shell.tabs.setActive`
- `shell.panes.reorderZ`
- `shell.panes.focus`

These are shell projection controls, not world-kernel truth.
