# Integritellent — Roadmap

This roadmap prioritizes engineering reliability, reproducibility, and safety. The MVP has proven the core loop:
- Dual-browser startup (UI + WebPanel), IPC connectivity
- CDP snapshot + interactables extraction from WebPanel
- Adapter v1 success path (demo-site v1)
- Adapter mismatch -> REBUILD -> apply patch -> success (demo-site v2)
- ActionLog JSONL persistence and UI tail

Next milestones focus on automation hardening and ecosystem readiness.

---

## Guiding Principles
- **Determinism over improvisation**: adapters + controlled actions first.
- **Observable and testable**: log-driven assertions over UI screenshot tests.
- **Safe-by-default**: explicit user consent and capability gating.
- **Compatibility & maintainability**: schema versioning, migration paths, stable file formats.

---

## Milestone M0 — Completed (MVP v0)
**Status**: Completed  
**Acceptance**:
- UI (app://ui/) + WebPanel stable launch; IPC ping works
- Snapshot returns `{url, origin, ax_tree_hash}`
- Interactables list extracted from AX tree
- Adapter run passes demo-site v1 end-to-end
- demo-site v2 triggers REBUILD; user selection updates adapter; rerun succeeds
- ActionLog (`actions.jsonl`) records key events; UI tails logs

---

## Milestone M1 — Automated Regression Runner (P0)
**Goal**: Replace purely manual E2E smoke tests with a repeatable headless/offscreen runner.

### Deliverables
1) **CLI Runner Mode**
- A non-interactive run mode (e.g., `Integritellent.exe --run-e2e demo`) that:
  - Launches CEF offscreen or hidden window
  - Runs adapter v1 (expect SUCCESS)
  - Switches to v2 and triggers REBUILD
  - Applies rebuild automatically using a deterministic selection strategy
  - Reruns adapter and expects SUCCESS
  - Exits with code 0 on success, non-zero on failure

2) **Log-driven Assertions**
- A small verifier that reads `actions.jsonl` and validates expected event sequences for:
  - v1 success
  - v2 rebuild + success

3) **CI Hook**
- GitHub Actions workflow for Windows that:
  - Builds C++ project
  - Builds UI
  - Runs demo-site (or a minimal embedded server) and executes CLI runner

### Acceptance
- One command completes the demo flow without UI interaction
- Stable in CI on Windows runner
- Failure produces a clear error message and a diagnostic bundle (see M3)

---

## Milestone M2 — Adapter Spec v0.1 + Better Diagnostics (P1)
**Goal**: Make adapters more robust and maintainable across site changes.

### Deliverables
- Adapter schema v0.1 additions (backwards compatible):
  - `match.url_prefixes[]` (narrower matching than origin alone)
  - `timeouts` per state/transition
  - `transition.retry` policy
  - Explicit `risk_tags` propagation for elements
  - Fingerprint decomposition (`parts`) and compatibility explanation

- REBUILD UI improvements:
  - Show why rebuild was triggered (fingerprint part mismatch, missing element, assertion failure)
  - Offer top candidates with reasons (role/name similarity, proximity)

### Acceptance
- demo-site v1/v2 still passes
- REBUILD panel displays an explicit cause and recommended candidates
- schema validation tool passes on all adapters

---

## Milestone M3 — Safety, Governance, and Capability Tokens (P2)
**Goal**: Replace scattered denylist/allowlist checks with an explicit capability model.

### Deliverables
- Capability-based gating for actions:
  - `CLICK`, `TYPE`, `EVALUATE_JS`, etc.
- Time-bound, origin-bound tokens (grant/revoke)
- Risk scoring that is explainable and logged
- Strong confirmation layer for high-risk intent (even if still non-automated)

### Acceptance
- SAFE mode blocks high-risk actions consistently
- Overrides are explicit, time-bound, audited, and reversible
- Logs contain reason codes for allow/deny decisions

---

## Milestone M4 — Packaging & Diagnostics (P3)
**Goal**: Make Integritellent easy to install and easy to debug in the field.

### Deliverables
- Windows packaging (zip or installer) bundling:
  - CEF runtime
  - UI dist assets
  - default configs
- Diagnostic bundle export:
  - last N lines of actions.jsonl
  - app logs
  - adapter versions
  - CEF version and build info

### Acceptance
- Fresh Windows VM can run without manual DLL copying
- Diagnostics bundle is generated on failure in CLI runner and on demand in UI

---

## LLM Integration Plan (Phased, Optional)
LLM integration is planned but constrained:
- **Phase A**: summarization, organization, candidate recommendations (no direct execution)
- **Phase B**: adapter patch proposals (human-in-the-loop) + regression verification
- **Phase C**: plan generation mapped to controlled actions and adapters, under policy gating

Non-goals remain unchanged: no captcha/2FA bypass, no auto-payments, no credential extraction.
