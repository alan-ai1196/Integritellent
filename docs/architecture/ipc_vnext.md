# IPC vNext Cutoff Note

This file is retained only as a historical cutoff note.

## Status

The old `vnext.*` and legacy `agent.*` runtime entry names described in the earlier Second Desktop refactor are no longer the active runtime contract surface.

Removed runtime entry names:

- `vnext.getState`
- `vnext.applyAction`
- `vnext.subscribeEvents`
- `world.events.poll`
- `agent.getState`
- `agent.applyAction`
- `agent.subscribeEvents`
- `agent.replayActions`
- `agent.configureAudit`

Replacement runtime entry names:

- `world.state.query`
- `world.action.apply`
- `capability.query` with `builtin.event.stream.query`
- `capability.query` with `builtin.agent.state.query`
- `capability.invoke` with `builtin.agent.action.apply`
- `capability.invoke` with `builtin.agent.actions.replay`
- `capability.invoke` with `builtin.agent.audit.configure`
- `capability.query` with `builtin.collab.peer.discover.query`
- `capability.query` with `builtin.collab.session.state.query`
- `capability.invoke` with `builtin.collab.session.host.start`
- `capability.invoke` with `builtin.collab.session.pair`
- `capability.invoke` with `builtin.collab.session.policy.set`
- `capability.invoke` with `builtin.collab.env.access.request`
- `capability.invoke` with `builtin.collab.event.push`

Workspace schema/view/block/run-detail reads remain explicit workspace-domain query names rather than capability ids, but should travel through the shared query plane and return query envelopes.

## Current source of truth

Use these files instead:

- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`

No new implementation work should target the removed names above.
