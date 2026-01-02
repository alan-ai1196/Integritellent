# Integritellent — Product Vision

Integritellent is a Chromium/CEF-based **workspace-first browser platform** that turns fragmented web experiences into **composable, auditable, reproducible workflows**.

It deliberately separates concerns:

- **Rendering & Site Execution (Chromium/CEF)**  
  Websites run unmodified in isolated WebContents.

- **Semantic Bridge (CDP/DevTools)**  
  Structured extraction (AX tree, interactables, stable fingerprints) and controlled actions (click/type/scroll/wait) with deterministic waits and logging.

- **Workspace Data Platform (SQLite + Block/Schema/Views)**  
  A Notion-inspired local database representing:
  - Pages/notes
  - Runs/rebuilds/events (indexed from ActionLog)
  - Snapshots/timeline (freeze/restore)
  - Future: templates, tasks, preferences  
  The same underlying blocks can be rendered through composable views.

- **Governance & Safety (Policy + Audit)**  
  Safe-by-default action gating, capability controls, and strong confirmation barriers for sensitive intents.

- **LLM Orchestration (Optional)**  
  LLMs can assist understanding and repair, but remain constrained by policy and audit trails. Execution happens via adapters and controlled actions, not free-form clicking.

## Core User Experience (What “v0” actually delivers)
1. **Unified Workspace**  
   Web pages, notes, adapters, runs, rebuilds, logs, and snapshots live in one consistent UI.

2. **Reproducible Work via Snapshots**  
   Users can “freeze” the workspace (layout + URLs + approximate scroll positions) and later restore it.  
   The timeline records low-noise milestones (run/rebuild lifecycle), turning work into a navigable history.

3. **Deterministic Automation via Adapters**  
   Repeatable tasks are encoded as adapter state machines with locators, assertions, and fingerprints.

4. **Self-healing Loop**  
   When a site changes, Integritellent detects mismatches and enters a rebuild/repair loop rather than silently failing.

5. **Audit & Diagnostics**  
   All automation and restore actions emit structured ActionLog events. Failures are diagnosable and reproducible. CI gates enforce integrity.

## What Integritellent is not
- Not a “do-anything agent” that freely navigates and clicks arbitrary sites without constraints.
- Not a payment bot. It does not bypass 2FA/captcha, scrape passwords, or auto-submit sensitive transactions.
- Not a re-hosting or redistribution platform. Websites remain rendered by Chromium/CEF and are not re-served.

## LLM Integration Philosophy (Planned, Optional)
LLMs—if enabled—will be introduced in constrained phases:
- LLMs generate **recommendations, summaries, candidate rankings, and patch proposals**.
- Execution always occurs via **policy-checked adapters and controlled actions**.
- Irreversible/sensitive operations require explicit user confirmation and are fully audited.

## Long-term explorations (Not in v0)
These ideas are intentionally out of scope for the current v0 track and should not drive near-term architecture:
- Deep browser/rendering rewrites (e.g., custom rendering layer / re-hosting UIs)
- Unified re-rendering of arbitrary sites into a single “super UI”
- Caching/replaying full semantic DOM/AX for arbitrary third-party sites
Any such exploration must preserve safety boundaries, legal constraints, and maintainability.

See `ROADMAP.md` for staged milestones, acceptance gates, and non-goals.