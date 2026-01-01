# Integritellent — Product Vision

Integritellent is a Chromium/CEF-based unified workspace browser that turns fragmented web experiences into composable, auditable, and self-healing semantic workflows. It separates concerns deliberately:

- **Rendering & Site Execution** (Chromium/CEF): websites run unmodified in isolated WebContents.
- **Semantic Bridge** (CDP/DevTools): structured extraction (AX tree, interactables, snapshots) and controlled actions (click/type/scroll/wait).
- **Adapters** (versioned specs): deterministic state machines with locators, assertions, and fingerprints.
- **Governance & Safety** (policy + audit): capability-gated actions, risk controls, and strong confirmation for sensitive operations.
- **LLM Orchestration** (optional): improves understanding, planning, and adapter repair while remaining strictly constrained by policies and audit trails.

Integritellent is designed to be:
- **Deterministic in execution**: automation is performed by adapters and a controlled action API—not by free-form pixel clicking.
- **Observable by default**: all key events are logged as structured records for debugging, replay, and audit.
- **Self-healing**: when a site changes, Integritellent detects mismatches and enters a rebuild/repair loop rather than silently failing.
- **Secure-by-design**: safe mode and policy gating are first-class, and sensitive actions require explicit user confirmation.

## What Integritellent is not
- Not a “do-anything agent” that freely navigates and clicks arbitrary websites without constraints.
- Not a payment bot. It does not bypass 2FA/captcha, scrape passwords, or auto-submit sensitive transactions.
- Not a re-hosting or re-distribution platform. Websites remain rendered by Chromium/CEF and are not re-served.

## Core User Experience
1. **Unified Workspace**: video, docs, web pages, notes, adapters, and logs live in one consistent UI.
2. **Semantic Interaction**: operations and extraction use structured representations (AX tree, interactables) rather than fragile image-based heuristics.
3. **Adapter-driven Automation**: repeatable tasks are encoded as adapters (state machine + locators + assertions + fingerprint).
4. **Self-healing Loop**: on site updates, Integritellent triggers REBUILD and updates adapters (human-in-the-loop or assisted).
5. **Audit & Replay**: all automation steps write to structured logs; failures are diagnosable and reproducible.

## LLM Integration Philosophy (Planned)
LLMs, if enabled, will be introduced in phases and will remain constrained:
- LLMs generate **recommendations, adapter patches, and plans**.
- Execution always occurs via **policy-checked adapters and controlled actions**.
- Sensitive operations remain user-confirmed and fully audited.

See `ROADMAP.md` for staged milestones and non-goals.
