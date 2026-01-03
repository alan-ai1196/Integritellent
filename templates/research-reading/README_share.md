# Integritellent Template (Safe)

Name: Research Reading
Description: Capture sources, claims, and follow-ups.
Entry page: page_home

Included:
- Schemas
- Views
- Pages (page/paragraph/code)

Not included:
- Runs / Rebuilds / Log events
- Snapshots / Payloads
- Session data (cookies/localStorage/tokens)

Safety:
- URLs are sanitized (query strings + hashes removed)
- Token keyword scan is best-effort and non-blocking

Import steps:
1. Open Integritellent
2. Settings -> Share -> Import Template...
3. Select the .integritellent-template.zip
4. Open the Start Here page
