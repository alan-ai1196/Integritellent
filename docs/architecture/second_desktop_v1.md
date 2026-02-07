# Second Desktop v1 Architecture

This document describes the current architecture baseline implemented in the repository.

## 1) Desktop Runtime Model

Second Desktop canvas state is modeled as a graph:
- `desktop_nodes` for pane/folder/icon-like state
- `desktop_edges` for reference relationships
- folder item ordering bindings
- legacy mapping table for migration traceability

The runtime treats pane state and geometry as one node entity.

## 2) Camera and Interaction

Canvas behavior:
- world-coordinate pane placement
- viewport camera transform (pan + zoom)
- WASD smooth pan
- blank-area drag pan
- edge-aware hit testing (edge hit blocks panning)

Pane size is rendered in stable pixel dimensions while position maps through camera transform.

## 3) Routing Model

Pane rendering is selected by URL scheme:
- `app://...` internal panes
- `plugin://...` plugin panes
- `http(s)://...` live web panes

No `pane.kind` switch is used; URL scheme is the routing contract.

## 4) Pane Lifecycle

Supported states:
- `open`
- `minimized`
- `closed`

Lifecycle behavior includes icon restore flows and offline-first recovery expectations.

## 5) Environment Isolation

Environment isolation is implemented using CEF `RequestContext` separation.
Pane-to-environment binding is persisted and managed through native/UI APIs.

## 6) Share and Import

Supported data transfer paths:
- `.integrishare` typed container (primary)
- template share zip payloads (starter content)

Import paths include selective content handling and conflict policies.

## 7) Plugins, Agent, Collaboration

v1 capabilities include:
- plugin commands/panes/settings/context hooks
- agent read/apply/subscribe + audit/replay flows
- collaboration baseline (pairing, host authority, sync primitives)

## 8) Storage Governance

Storage management includes category accounting, quota checks, GC policy, and degradation behavior.

## 9) Verification and Gates

Runner and CI enforce the baseline through selfchecks including:
- node migration
- camera behavior
- desktop performance guard
- native lifecycle guard
- dock/newtab/empty-workspace defaults
- env/share/storage/plugin/agent/collab checks

## 10) Post-P20 Notes

P20 hardened:
- stale browser-close callback handling for pane/browser identity
- native lifecycle guardrails and UI-thread safety checks
- desktop rendering perf guard with metric outputs
