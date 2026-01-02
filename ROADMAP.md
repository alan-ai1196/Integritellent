# Integritellent — Roadmap

This roadmap reflects the **current implemented direction and state** of Integritellent. It is execution-oriented: each milestone includes explicit acceptance checks and “done” criteria.

Integritellent prioritizes engineering reliability, reproducibility, and safety. The project has evolved beyond a pure “agentic browser MVP” into a **workspace-first browser platform**:

- A Notion-inspired **Block / Schema / Views** data model backed by SQLite
- A stable automation loop (Adapters + self-heal + ActionLog)
- A reproducible “time machine” layer (Snapshots + Timeline + Restore)
- Deterministic local + CI verification gates

---

## Guiding Principles

- **Determinism over improvisation**: adapters + controlled actions first; no unconstrained pixel agents.
- **Observable and testable**: log-driven assertions and selfchecks over screenshot-based testing.
- **Safe-by-default**: explicit user consent and capability gating; irreversible actions require strong confirmation.
- **Compatibility & maintainability**: schema versioning, forward-only migrations, stable file formats.
- **Reproducibility as a product feature**: workspaces can be exported/imported; snapshots can be restored.

---

## Always-on Verification Gates (Must Stay Green)

### Gate A — Release E2E (Runner)
Run the full demo flow deterministically:
.\out\build\bin\Release\IntegritellentRunner.exe --run-e2e=demo --start-demo-site --verify-actions --out-dir=F:\Integritellent\out\e2e_runs

arduino
复制代码

### Gate B — Snapshot Integrity (Runner)
Validate snapshot ownership, payload integrity (digest/size), idempotency, retention, and delete cascade:
.\out\build\bin\Release\IntegritellentRunner.exe --snapshot-selfcheck --out-dir=F:\Integritellent\out\e2e_runs<latest_run_dir>

yaml
复制代码

CI must execute Gate A and then Gate B.

---

## Milestone M0 — Completed (Automation MVP v0)
**Status**: Completed

**What it proved**
- Dual-browser startup (UI + WebPanel) with IPC connectivity
- CDP snapshot + interactables extraction from WebPanel
- Adapter v1 success path (demo-site v1)
- Adapter mismatch -> REBUILD -> apply patch -> success (demo-site v2)
- ActionLog JSONL persistence and UI tail

**Acceptance**
- UI (app://ui/) + WebPanel stable launch; IPC ping works
- Snapshot returns `{url, origin, ax_tree_hash}`
- Interactables list extracted
- Adapter run passes demo-site v1 end-to-end
- demo-site v2 triggers REBUILD; user selection updates adapter; rerun succeeds
- ActionLog (`actions.jsonl`) records key events; UI tails logs

---

## Milestone M1 — Completed (Hermetic Regression Runner + Diagnostics)
**Status**: Completed

**Goal**: Replace manual E2E smoke tests with a repeatable runner and CI gate.

**Deliverables completed**
- Runner binary (Release) that can:
  - start/stop demo-site (`--start-demo-site`)
  - run demo E2E (`--run-e2e=demo`)
  - verify ActionLog sequences (`--verify-actions`)
- Deterministic waits/timeouts replacing fixed sleeps
- Debug shutdown stability (runner can run in Debug without shutdown DCHECK)
- CI workflow builds UI + native Release, runs runner, uploads diagnostics on failure

**Acceptance**
- Gate A passes locally and in CI
- Failures produce diagnostics artifacts usable for debugging

---

## Milestone M2 — Completed (Adapter Spec v0.1 + Rebuild Explainability)
**Status**: Completed

**Goal**: Make adapters maintainable across site changes and rebuilds explainable.

**Deliverables completed**
- Adapter spec v0.1 enhancements (backward compatible):
  - fingerprint decomposition and mismatch explanations
  - rebuild candidate ranking with score breakdown
  - schema validation and migration rules
- UI displays rebuild reasons and recommendations
- validate_adapters tool passes and demo adapters still load

**Acceptance**
- demo-site v1/v2 still passes Gate A
- REBUILD UI shows explicit mismatch reasons + ranked candidates

---

## Milestone M3 — Completed (Workspace Data Platform: Block / Schema / Views)
**Status**: Completed

**Goal**: Introduce a Notion-inspired, durable data layer for all workspace artifacts.

**Deliverables completed**
- SQLite workspace DB with migrations, WAL/busy_timeout, corruption recovery
- StoreWorker + Store API (prepared statements, transactions, canonical JSON)
- Block/Property/Relation model
- Schema + Views model and View Engine v0 (table views + pagination)
- Seeded default schemas/views + Home page blocks
- Workspace UI driven by views (queryView)
- actions.jsonl indexer into DB blocks (runs/rebuilds/events), with offsets and pagination queries
- workspace export/import bundle primitives
- workspace selfcheck/repair tooling

**Acceptance**
- Gate A passes; Workspace UI lists runs via queryView; run detail shows rebuild + events
- Export/import restores workspace data
- Selfcheck/repair tools succeed on normal profiles

---

## Milestone M4 — Completed (档一 v0 Release Candidate: Snapshot / Timeline / Restore)
**Status**: Completed

**Goal**: Deliver a “time machine” layer to freeze/restore workspace reading/working state safely.

**Deliverables completed**
- Snapshot block type + schema/views + sidecar payload storage (digest/size)
- Manual Freeze Snapshot (bounded capture)
- Restore pipeline (layout + URL + scroll best-effort) with deterministic waits and ActionLog restore events
- Timeline UI (list, restore, pin/delete, retention)
- Auto snapshots triggered from indexer ingestion stream (low-noise triggers + debounce + idempotency)
- Deterministic snapshot verification:
  - `--snapshot-selfcheck`
- CI runs snapshot selfcheck after E2E and uploads snapshot artifacts on failure

**Acceptance**
- Gate A and Gate B both pass locally and in CI

---

## Next: Milestone M5 — Public v0 Packaging & Distribution (Planned)
**Goal**: Ship a consumable Windows v0 release that users can install/run easily.

**Deliverables**
- Release packaging:
  - portable zip bundle (or installer)
  - includes CEF runtime, UI assets, default configs
- Version/build metadata:
  - app version, commit hash, DB schema_version, CEF version
- “Support bundle” export:
  - workspace db, snapshots metadata, recent ActionLog tail, build info
- Documentation overhaul:
  - Quickstart
  - Troubleshooting
  - How to reset/backup/restore workspace safely

**Acceptance**
- A fresh Windows VM can run the app from the packaged artifact without manual DLL copying
- Quickstart can reproduce a working workspace and run the demo flow

---

## “档二 / 档三” (Higher Moat, Optional, Planned)

### 档二 — Deep Workflow Blocks & Knowledge Capture (Planned)
**Goal**: Make the workspace useful daily, independent of LLMs.

Examples:
- Clip/Pin web content into Pages as structured blocks (quotes/headings/links)
- Search across pages/runs/snapshots
- Better page editor (block types, keyboard workflows)

### 档三 — Strictly Constrained LLM Integration (Optional)
LLM integration is planned but constrained:
- LLMs can propose summaries, organization, rebuild suggestions, and patch drafts
- Execution remains via policy-checked adapters and controlled actions
- Sensitive/irreversible operations remain user-confirmed with audit trails
Non-goals remain unchanged: no captcha/2FA bypass, no auto-payments, no credential extraction.

---

## Non-goals (v0 and beyond unless explicitly revisited)
- No “free-form agent” that clicks arbitrary websites without constraints
- No payment automation; no bypassing security controls
- No re-hosting websites: pages remain rendered by Chromium/CEF