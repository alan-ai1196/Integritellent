# CI Gates Plan

This document turns the audit gate recommendations into concrete CI/selfcheck work.

## Immediate gates to land

### 1. Workflow concurrency

Status: planned in R0, lightweight and safe to enable immediately.

Target:
- workflow-level concurrency on `.github/workflows/e2e.yml`
- group by workflow name + ref
- `cancel-in-progress: true`

Reason:
- prevent expensive overlapping Windows CEF builds on the same branch
- align with GitHub Actions best practices

### 2. Failure triage bundle

Status: partial coverage already exists.

Current baseline:
- many selfchecks already upload artifacts on failure
- diagnostics zip/raw fallback already exists

Next step:
- consolidate failure triage into a predictable bundle that always includes runner outputs, DB, manifest-ish metadata, selfcheck stdout, and diagnostics traces

### 3. God-file growth gate

Status: baseline measurement needed.

Targets:
- `src/app/cef/ipc_router.cc`
- `apps/ui/src/App.tsx`

Phase plan:
- R0: emit warning/baseline metrics
- R3/R4 onward: convert to hard threshold or bounded-delta failure

### 4. Legacy symbol gate

Status: active for runtime desktop write paths.

Current baseline:
- inventory report for runtime `desktop.*` write paths is emitted in CI and uploaded as an artifact
- hard-fail gate for runtime `desktop.*` write paths is now enabled in CI
- older `state.getWorkbenchState` / `tab.*` / `pane.*` symbol gate remains intact

Next step:
- keep docs and migration notes outside runtime-target globs
- extend the gate from desktop write-path regressions to broader contract-shape enforcement once R2 begins

### 5. IPC contract gate

Status: partial.

Current baseline:
- `vnext.subscribeEvents` is no longer a poll stub and is backed by `actions.jsonl` cursor polling
- runner now has a dedicated `--world-events-selfcheck` to verify unified event-stream filtering, cursor progression, envelope coherence (`ok`, `source_method`, action/result type match), `contract_version`, optional `correlation_id` behavior, and `node.delete` payload shape
- runner now has a dedicated `--vnext-state-selfcheck` to verify migrated `vnext.getState` / `agent.getState` envelopes, including `contract_version`, graph payload counts, folder-item projection, legacy mapping presence, full empty-workspace shape, shared workspace selection precedence (including explicit missing requests, no-default first-workspace fallback, and persisted `last_workspace_id` even without a default workspace), empty/non-string/malformed/dangling `ui_settings.json` fallback behavior, `agent.state_read` audit override semantics (including stable empty-state audit payloads), and agent-only query metadata
- that shared workspace-selection coverage now also includes a populated-workspace explicit missing `ui_settings.json` path, asserting both endpoints still fall back to the default workspace when one exists
- that populated workspace-selection coverage now also includes the missing-request-over-missing-settings-path branch, asserting both endpoints still fall back to the default workspace when both the explicit request and settings path fail to resolve a selection
- that populated workspace-selection coverage now also includes the request-over-missing-settings-path branch, asserting both endpoints still honor explicit `workspace_id` before the default-workspace fallback when the settings path does not exist
- that populated workspace-selection coverage now also includes the request-over-empty-string-settings branch, asserting both endpoints still honor explicit `workspace_id` before falling back from an invalid persisted `last_workspace_id`
- that populated workspace-selection coverage now also includes the missing-request-over-empty-string-settings branch, asserting both endpoints still fall back to the default workspace when both the explicit request and empty-string persisted `last_workspace_id` fail to resolve a selection
- that populated workspace-selection coverage now also includes the request-over-non-string-settings branch, asserting both endpoints still honor explicit `workspace_id` before falling back from a non-string persisted `last_workspace_id`
- that populated workspace-selection coverage now also includes the missing-request-over-non-string-settings branch, asserting both endpoints still fall back to the default workspace when both the explicit request and non-string persisted `last_workspace_id` fail to resolve a selection
- that populated workspace-selection coverage now also includes the request-over-dangling-settings branch, asserting both endpoints still honor explicit `workspace_id` before falling back from a persisted `last_workspace_id` that no longer resolves
- that populated workspace-selection coverage now also includes the missing-request-over-dangling-settings branch, asserting both endpoints still fall back to the default workspace when both the explicit request and dangling persisted `last_workspace_id` fail to resolve a selection
- that populated workspace-selection coverage now also includes the request-over-malformed-settings branch, asserting both endpoints still honor explicit `workspace_id` before falling back from malformed `ui_settings.json`
- that populated workspace-selection coverage now also includes the missing-request-over-malformed-settings branch, asserting both endpoints still fall back to the default workspace when both the explicit request and malformed `ui_settings.json` fail to resolve a selection
- that invalid-settings fallback coverage now explicitly checks the populated-workspace agent mirror too, so `agent.getState` cannot drift from `vnext.getState` when `ui_settings.json` is empty-string, non-string, malformed, or dangling
- that shared workspace-selection coverage also now includes the no-default + missing-request branch, asserting both endpoints still fall back to the first workspace when neither the request nor persisted settings resolve
- that no-default workspace-selection coverage now also includes the missing-request-over-persisted branch, asserting both endpoints keep the first-workspace fallback even when `ui_settings.json` contains a valid persisted selection
- that no-default workspace-selection coverage now also includes a valid explicit request branch, asserting both endpoints still honor `workspace_id` before first-workspace fallback when no default workspace exists
- that no-default workspace-selection coverage now also includes the request-over-persisted branch, asserting both endpoints still honor explicit `workspace_id` before a valid persisted `last_workspace_id`
- that no-default workspace-selection coverage also now includes an explicit missing `ui_settings.json` path, asserting both endpoints still fall back to the first workspace when no default workspace exists
- that no-default workspace-selection coverage also now includes the request-over-missing-settings-path branch, asserting both endpoints still honor explicit `workspace_id` before the first-workspace fallback when the settings path does not exist
- that no-default workspace-selection coverage also now includes the missing-request-over-missing-settings-path branch, asserting both endpoints still fall back to the first workspace when neither the explicit request nor the missing settings path can resolve a selection
- that no-default workspace-selection coverage now also includes invalid persisted settings (empty-string, non-string, malformed, and dangling), asserting both endpoints still fall back to the first workspace when no default workspace exists
- that no-default workspace-selection coverage now also includes the request-over-empty-string-settings branch, asserting both endpoints still honor explicit `workspace_id` before first-workspace fallback when persisted `last_workspace_id` is an empty string
- that no-default workspace-selection coverage now also includes the missing-request-over-empty-string-settings branch, asserting both endpoints still fall back to the first workspace when both the explicit request and persisted `last_workspace_id` fail to resolve a selection
- that no-default workspace-selection coverage now also includes the request-over-non-string-settings branch, asserting both endpoints still honor explicit `workspace_id` before first-workspace fallback when persisted `last_workspace_id` is non-string
- that no-default workspace-selection coverage now also includes the missing-request-over-non-string-settings branch, asserting both endpoints still fall back to the first workspace when both the explicit request and persisted non-string `last_workspace_id` fail to resolve a selection
- that no-default workspace-selection coverage now also includes the request-over-dangling-settings branch, asserting both endpoints still honor explicit `workspace_id` before first-workspace fallback when persisted `last_workspace_id` no longer resolves
- that no-default workspace-selection coverage now also includes the missing-request-over-dangling-settings branch, asserting both endpoints still fall back to the first workspace when both the explicit request and dangling persisted `last_workspace_id` fail to resolve a selection
- that no-default workspace-selection coverage now also includes the request-over-malformed-settings branch, asserting both endpoints still honor explicit `workspace_id` before first-workspace fallback when `ui_settings.json` is malformed
- that no-default workspace-selection coverage now also includes the missing-request-over-malformed-settings branch, asserting both endpoints still fall back to the first workspace when both the explicit request and malformed `ui_settings.json` fail to resolve a selection
- the state selfcheck also covers the empty-database + missing-request branch, asserting both endpoints stay successful and return the normal empty-state shape instead of failing the query
- the state selfcheck also covers the empty-database + missing-settings-file branch, asserting both endpoints stay successful and return the normal empty-state shape when an explicit `ui_settings.json` path does not exist yet
- the state selfcheck also covers the empty-database + missing-request-over-missing-settings branch, asserting both endpoints still return the normal successful empty-state shape when both the explicit request and settings path fail to resolve
- the state selfcheck also covers the empty-database + dangling persisted-selection branch, asserting both endpoints still return the normal successful empty-state shape instead of synthesizing a selection
- the state selfcheck also covers the empty-database + missing-request-over-dangling branch, asserting both endpoints still return the normal successful empty-state shape when both the explicit request and dangling persisted selection fail to resolve
- the state selfcheck also covers the empty-database + empty-string persisted-selection branch, asserting both endpoints still return the normal successful empty-state shape instead of synthesizing a selection
- the state selfcheck also covers the empty-database + missing-request-over-empty-string branch, asserting both endpoints still return the normal successful empty-state shape when both the explicit request and persisted empty-string selection fail to resolve
- the state selfcheck also covers the empty-database + non-string persisted-selection branch, asserting both endpoints still return the normal successful empty-state shape instead of synthesizing a selection
- the state selfcheck also covers the empty-database + missing-request-over-non-string branch, asserting both endpoints still return the normal successful empty-state shape when both the explicit request and persisted non-string selection fail to resolve
- the state selfcheck also covers the empty-database + malformed-settings branch, asserting both endpoints still return the normal successful empty-state shape instead of failing the query
- the state selfcheck also covers the empty-database + missing-request-over-malformed branch, asserting both endpoints still return the normal successful empty-state shape when both the explicit request and malformed settings fail to resolve
- populated `agent.state_read` audit coverage now also exercises the no-default selected branch, asserting the logged `workspace_id` follows first-workspace fallback with zero node/edge counts when no default workspace exists
- populated `agent.state_read` audit coverage now also exercises the no-default requested-selected branch, asserting the logged payload mirrors the explicit `workspace_id` selection before first-workspace fallback is considered
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request path, asserting the logged `workspace_id` follows first-workspace fallback with zero node/edge counts
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-missing-settings path, asserting the same first-workspace/zero-count payload is logged when the settings path is absent too
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-empty-string path, asserting the same first-workspace/zero-count payload is logged when persisted selection is an empty string too
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-non-string path, asserting the same first-workspace/zero-count payload is logged when persisted selection is non-string too
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-persisted path, asserting the same first-workspace/zero-count payload is logged even when a valid persisted selection is present too
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-dangling path, asserting the same first-workspace/zero-count payload is logged when persisted selection no longer resolves
- populated `agent.state_read` audit coverage now also exercises the no-default + missing-request-over-malformed path, asserting the same first-workspace/zero-count payload is logged when settings parsing fails too
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request path, asserting the logged payload falls back to the default workspace with zero node/edge counts
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-settings-path branch, asserting the logged payload falls back to the default workspace with zero node/edge counts when the settings path is absent
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request-over-missing-settings-path branch, asserting the logged payload still falls back to the default workspace with zero node/edge counts when neither input resolves
- populated `agent.state_read` audit coverage now also exercises the default-workspace request-over-missing-settings-path branch, asserting the logged payload mirrors the explicit `workspace_id` selection even when the settings path is absent
- populated `agent.state_read` audit coverage now also exercises the default-workspace empty-string-settings branch, asserting the logged payload falls back to the default workspace with zero node/edge counts when persisted selection is empty-string
- populated `agent.state_read` audit coverage now also exercises the default-workspace request-over-empty-string-settings branch, asserting the logged payload mirrors the explicit `workspace_id` selection even when persisted selection is an empty string
- populated `agent.state_read` audit coverage now also exercises the default-workspace non-string-settings branch, asserting the logged payload falls back to the default workspace with zero node/edge counts when persisted selection is non-string
- populated `agent.state_read` audit coverage now also exercises the default-workspace request-over-non-string-settings branch, asserting the logged payload mirrors the explicit `workspace_id` selection even when persisted selection is non-string
- populated `agent.state_read` audit coverage now also exercises the default-workspace dangling-settings branch, asserting the logged payload falls back to the default workspace with zero node/edge counts when persisted selection no longer resolves
- populated `agent.state_read` audit coverage now also exercises the default-workspace request-over-dangling-settings branch, asserting the logged payload mirrors the explicit `workspace_id` selection even when persisted selection no longer resolves
- populated `agent.state_read` audit coverage now also exercises the default-workspace malformed-settings branch, asserting the logged payload falls back to the default workspace with zero node/edge counts when settings parsing fails
- populated `agent.state_read` audit coverage now also exercises the default-workspace request-over-malformed-settings branch, asserting the logged payload mirrors the explicit `workspace_id` selection even when settings parsing fails
- populated `agent.state_read` audit coverage now also exercises the default-selected branch, asserting the logged payload records the default workspace with zero node/edge counts when no explicit `workspace_id` is supplied
- populated `agent.state_read` audit coverage now also exercises the persisted-selected branch, asserting the logged payload records the persisted `last_workspace_id` workspace before any default-workspace fallback is considered
- populated `agent.state_read` audit coverage now also exercises the requested-over-persisted branch, asserting the logged payload still mirrors the explicit `workspace_id` selection even when persisted selection is valid
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request-over-empty-string branch, asserting the logged payload still falls back to the default workspace with zero node/edge counts when both inputs fail to resolve
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request-over-non-string branch, asserting the logged payload still falls back to the default workspace with zero node/edge counts when persisted selection is non-string too
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request-over-dangling branch, asserting the logged payload still falls back to the default workspace with zero node/edge counts when persisted selection no longer resolves too
- populated `agent.state_read` audit coverage now also exercises the default-workspace missing-request-over-malformed branch, asserting the logged payload still falls back to the default workspace with zero node/edge counts when settings parsing fails too
- empty `agent.state_read` audit coverage now also exercises the missing-settings-file path, asserting the same stable null/zero payload is logged for both empty read variants
- empty `agent.state_read` audit coverage now also exercises the empty-string persisted-selection path, asserting the same stable null/zero payload is logged for that invalid-settings variant too
- empty `agent.state_read` audit coverage now also exercises the non-string persisted-selection path, asserting the same stable null/zero payload is logged for that invalid-settings variant too
- empty `agent.state_read` audit coverage now also exercises the dangling persisted-selection path, asserting the same stable null/zero payload is logged when `last_workspace_id` no longer resolves
- empty `agent.state_read` audit coverage now also exercises the malformed-settings path, asserting the same stable null/zero payload is logged when `ui_settings.json` cannot be parsed
- empty `agent.state_read` audit coverage now also exercises the missing-request path, asserting the same stable null/zero payload is logged when an explicit `workspace_id` does not resolve in an empty database
- empty `agent.state_read` audit coverage now also exercises the missing-request-over-missing-settings path, asserting the same stable null/zero payload is logged when both the explicit request and settings path fail to resolve in an empty database
- empty `agent.state_read` audit coverage now also exercises the missing-request-over-empty-string path, asserting the same stable null/zero payload is logged when both the explicit request and persisted empty-string selection fail to resolve in an empty database
- empty `agent.state_read` audit coverage now also exercises the missing-request-over-non-string path, asserting the same stable null/zero payload is logged when both the explicit request and persisted non-string selection fail to resolve in an empty database
- empty `agent.state_read` audit coverage now also exercises the missing-request-over-dangling path, asserting the same stable null/zero payload is logged when both the explicit request and persisted dangling selection fail to resolve in an empty database
- empty `agent.state_read` audit coverage now also exercises the missing-request-over-malformed path, asserting the same stable null/zero payload is logged when both the explicit request and malformed settings fail to resolve in an empty database
- empty `agent.state_read` audit coverage also now verifies explicit `audit_read=false` still suppresses emission for empty reads even when empty-read auditing is enabled by default
- empty `agent.state_read` audit coverage also now verifies explicit `audit_read=true` still opt-ins empty reads to the same stable null/zero payload when empty-read auditing is disabled by default
- CI runs the world events selfcheck and uploads its artifacts on failure

Plan:
- validate allowed method families and envelope shape
- prevent new ad hoc method sprawl
- require contract versioning, correlation-ready fields, and deterministic state/query envelopes for migrated surfaces

### 6. Env boundary gate

Status: not implemented.

Plan:
- scan persistent output roots and require env ownership declarations
- flag bypass paths outside governance/env ownership surfaces

### 7. Snapshot/share round-trip gate

Status: not implemented as one unified round-trip flow.

Plan:
- export -> remove local state -> import -> run consistency/invariant selfcheck
- move from legacy-vnext comparison to pure vnext invariant checks after cutoff

### 8. Consistency / invariants suite

Status: runner has strong selfcheck infrastructure.

Plan:
- before R8: add legacy-vnext consistency suite
- after R8: replace with pure vnext graph invariants suite

## Runner hooks available now

The runner already exposes a strong base for future checks in `src/runner/main.cc`, including:

- workspace selfcheck
- node migration selfcheck
- graph link spawn selfcheck
- env isolation selfcheck
- storage gc selfcheck
- snapshot/share selfchecks
- livepane / quick-resume / plugin / agent audit / collab selfchecks

These should be extended, not replaced.

## Implementation sequence

1. R0: workflow concurrency + god-file baseline warning + remediation docs
2. R1: legacy symbol inventory report, then hard fail after caller freeze ✅
3. R2: IPC contract docs + envelope validation gate
4. R5/R6: env boundary, plugin capability, audit completeness, storage enforcement gates
5. R7/R8: round-trip gate + pure vnext invariants + final legacy symbol ban

## Success criteria

- every new architecture rule is enforced by CI or runner selfcheck
- failure output is downloadable without rerunning locally
- legacy regressions are blocked mechanically, not by reviewer memory
- god files stop growing while capability splits are in progress
