# Integritellent Vision

Integritellent is a workspace-first browser desktop for reliable, auditable web work.

Core principles:
- Deterministic workflows over opaque automation
- Strong local ownership of data and artifacts
- Reproducible actions with explicit audit trails
- Safe defaults with bounded capabilities

Product direction:
- Model all desktop state as graph nodes and edges
- Keep internal tooling inside pane routes (`app://...`)
- Isolate web session context per environment (`RequestContext`)
- Treat share/import/export as first-class, typed containers
- Keep CI selfchecks as release gates, not optional tests

The current baseline is Second Desktop v1 with native + UI + storage + CI paths integrated.
