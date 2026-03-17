# IPC vNext Cutoff Note

This file is retained only as a historical cutoff note.

## Status

The old `vnext.*` and legacy `agent.*` runtime entry names described in the earlier Second Desktop refactor are no longer the active runtime contract surface.

Removed runtime entry names:

- `vnext.getState`
- `vnext.applyAction`
- `vnext.subscribeEvents`
- `agent.getState`
- `agent.applyAction`
- `agent.subscribeEvents`

Replacement runtime entry names:

- `world.state.query`
- `world.action.apply`
- `world.events.poll`
- `agent.state.query`
- `agent.action.apply`
- `agent.events.poll`

## Current source of truth

Use these files instead:

- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`

No new implementation work should target the removed names above.
