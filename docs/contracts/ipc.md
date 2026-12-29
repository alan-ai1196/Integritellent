# IPC operations

This inventory describes the shared and desktop operations. Check the running host's support report for its actual subset.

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

This is the inventory of the merged client. The current handler may resolve a stale ID to the default workspace. The [replacement requirements](../ARCHITECTURE.md#workspace-selection-and-mutations) retire that behavior and the mapping field.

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

## Domain Command Surfaces

The following remain explicit domain command names instead of capability ids:

- `env.create`
- `env.setDefault`
- `env.delete`
- `env.bindPane`
- `workspace.create`
- `workspace.update`
- `workspace.copy`
- `workspace.delete`
- `workspace.setDefault`
- `workspace.switch`
- `node.create`
- `node.move`
- `node.delete`
- `node.setContent`
- `node.setMeta`
- `snapshot.workspace.create`
- `snapshot.workspace.freeze`
- `snapshot.workspace.restore`
- `snapshot.workspace.pin`
- `snapshot.workspace.delete`
- `snapshot.pane.create`
- `snapshot.pane.restore`
- `audit.reindex`
- `share.exportTemplateSafe`
- `share.importTemplateSafe`

These commands travel through the shared command plane and return `CommandEnvelope` responses with shared correlation/context/target/meta fields.

## Infrastructure Command Surfaces

The following remain explicit infrastructure-scoped commands instead of capability ids:

- `system.requestExit`
- `runtime.attachPane`
- `runtime.setPaneBounds`
- `runtime.detachPane`
- `runtime.navigatePane`
- `runtime.goBack`
- `runtime.goForward`
- `runtime.reloadPane`
- `runtime.stopPane`
- `runtime.restoreScroll`
- `runtime.cacheNow`
- `runtime.cancelCache`
- `shell.pickDirectory`
- `shell.pickFile`
- `shell.openPath`
- `diagnostics.collectBundle`
- `diagnostics.setSafeModeOverride`

These stay out of the capability plane, but they still travel through the shared command plane and return `CommandEnvelope` responses with shared correlation/context/target/meta fields. Their envelope `meta.infra_scope` declares the scoped surface (`system`, `runtime`, `shell`, or `diagnostics`).

## Workspace Domain Query Surfaces

The following remain explicit workspace-domain queries instead of capability ids:

- `workspace.list`
- `workspace.get`
- `workspace.listSchemas`
- `workspace.getSchema`
- `workspace.listViews`
- `workspace.getView`
- `workspace.queryView`
- `workspace.listChildren`
- `workspace.queryRuns`
- `workspace.getBlock`
- `workspace.getRunDetail`
- `workspace.getOpStatus`
- `workspace.getIndexerStatus`
- `workspace.getLogEventPayload`

These remain first-class workspace-domain query names, but they travel through the shared query plane and return `QueryEnvelope` responses with shared correlation/context/target/meta fields.

## Domain Query Surfaces

The following remain explicit non-workspace domain queries instead of capability ids:

- `env.list`
- `share.templates.list`
- `snapshot.pane.list`

These also travel through the shared query plane and return `QueryEnvelope` responses with shared correlation/context/target/meta fields.

## Infrastructure Query Surfaces

The following remain explicit infrastructure-scoped queries instead of capability ids:

- `system.ping`
- `system.getBuildInfo`
- `runtime.getLiveState`
- `diagnostics.tailLogs`
- `diagnostics.getSnapshot`
- `diagnostics.listInteractables`

These stay out of the capability plane, but they still travel through the shared query plane and return `QueryEnvelope` responses with shared correlation/context/target/meta fields. Their envelope `meta.infra_scope` declares the scoped surface (`system`, `runtime`, or `diagnostics`).

## Agent surfaces retained

No direct `agent.*` execution entrypoints remain in the active runtime contract summary.

Active agent command/query execution now flows through capability-plane surfaces instead of direct `agent.state.query`, `agent.action.apply`, `agent.events.poll`, `agent.replayActions`, or `agent.configureAudit` entrypoints.

## Capability plane surfaces

- `registry.listCapabilities`
- `registry.getCapability`
- `capability.invoke`
- `capability.query`

`registry.listCapabilities` returns a query envelope for the capability registry descriptor list.
The payload uses the shared `DiscoveryResult<T>` / `DiscoveryReport` contract from `docs/contracts/discovery-report.md`.
For capability discovery, the returned item array is `items`.

`registry.getCapability` returns a query envelope for a single capability descriptor.
It is also subject to discovery-time policy checks; a caller that cannot discover the descriptor cannot read it through `registry.getCapability`.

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

- `builtin.event.stream.query`
- `builtin.ui.settings.query`
- `builtin.storage.governance.query`
- `builtin.storage.gc.run`
- `builtin.agent.state.query`
- `builtin.plugin.registry.query`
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
- `builtin.plugin.context_action.invoke`
- `builtin.plugin.settings.update`

Successful invocations emit `capability.invoked` audit events through the shared envelope contract.

`capability.query("builtin.plugin.registry.query")` also uses the shared
`DiscoveryResult<T>` / `DiscoveryReport` contract from `docs/contracts/discovery-report.md`.
For plugin discovery, the returned item array is `items`, and plugin-specific aggregate reporting lives under
`report.subject_specific`.

## Collab surfaces retained

No direct `collab.*` execution entrypoints remain in the active runtime contract summary.

Collab command/query execution now flows through capability-plane surfaces. Collab audit entries continue to store event envelopes under the `collab` channel so correlation/context/target metadata stays aligned with the rest of runtime.

## Shell surfaces retained

Some shell-only interaction methods remain explicitly shell-scoped rather than world-scoped:

- `shell.tabs.reorder`
- `shell.tabs.setActive`
- `shell.panes.focus`

These are shell projection controls, not world-kernel truth.
