# Action Log Format

Action logs are written as JSON Lines in:
- `%APPDATA%\Integritellent\logs\actions.jsonl`

Each line is one event object.
Common fields include:
- `ts` or `ts_ms`
- `kind`
- `level`
- `run_id`
- contextual payload data

Agent and automation actions are auditable, replay-aware, and consumed by runner selfchecks and diagnostics tooling.
