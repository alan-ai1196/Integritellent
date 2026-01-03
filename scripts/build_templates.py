import json
import os
import pathlib
import sqlite3
import subprocess
import time
import zipfile


def repo_root() -> pathlib.Path:
    return pathlib.Path(__file__).resolve().parents[1]


def read_version(root: pathlib.Path) -> str:
    version_path = root / "VERSION"
    if version_path.exists():
        return version_path.read_text(encoding="utf-8").strip()
    return "0.0.0"


def read_git_sha(root: pathlib.Path) -> str:
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"], cwd=str(root), stderr=subprocess.DEVNULL
        )
        return out.decode("utf-8").strip()
    except Exception:
        return "unknown"


def dump_canon(obj) -> str:
    return json.dumps(obj, ensure_ascii=True, separators=(",", ":"), sort_keys=True)


def build_schema_json(schema_id, name, block_type, title_key, properties):
    return dump_canon(
        {
            "schema_version": "0.1",
            "schema_id": schema_id,
            "name": name,
            "block_type": block_type,
            "title_key": title_key,
            "properties": properties,
        }
    )


def build_view_json(view_id, schema_id, name, view_type, columns, filters, sort, page_size):
    return dump_canon(
        {
            "view_version": "0.1",
            "view_id": view_id,
            "schema_id": schema_id,
            "name": name,
            "type": view_type,
            "columns": columns,
            "filters": filters,
            "sort": sort,
            "page_size": page_size,
        }
    )


def latest_schema_version(root: pathlib.Path) -> int:
    migrations = root / "src" / "store" / "migrations"
    versions = []
    for entry in migrations.glob("*.sql"):
        try:
            prefix = entry.name.split("_", 1)[0]
            versions.append(int(prefix))
        except Exception:
            continue
    return max(versions) if versions else 0


def create_template_db(db_path: pathlib.Path, pages, now_ms, schema_version):
    conn = sqlite3.connect(str(db_path))
    cur = conn.cursor()
    cur.executescript(
        """
CREATE TABLE IF NOT EXISTS schema_version (
  version INTEGER PRIMARY KEY,
  applied_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS blocks (
  id TEXT PRIMARY KEY,
  type TEXT NOT NULL,
  parent_id TEXT NULL,
  created_at INTEGER,
  updated_at INTEGER,
  position INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS properties (
  block_id TEXT NOT NULL,
  key TEXT NOT NULL,
  value_type TEXT NOT NULL,
  value_json TEXT NOT NULL,
  PRIMARY KEY (block_id, key)
);
CREATE TABLE IF NOT EXISTS relations (
  from_block_id TEXT NOT NULL,
  to_block_id TEXT NOT NULL,
  rel_type TEXT NOT NULL,
  PRIMARY KEY (from_block_id, to_block_id, rel_type)
);
CREATE TABLE IF NOT EXISTS schemas (
  schema_id TEXT PRIMARY KEY,
  name TEXT,
  schema_json TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS views (
  view_id TEXT PRIMARY KEY,
  schema_id TEXT NOT NULL,
  name TEXT,
  view_type TEXT NOT NULL,
  view_json TEXT NOT NULL
);
"""
    )
    cur.execute(
        "INSERT INTO schema_version (version, applied_at) VALUES (?, ?)",
        (schema_version, now_ms),
    )

    runs_props = {
        "_title": {"type": "text"},
        "_status": {"type": "select", "options": ["SUCCESS", "FAILED", "REBUILD"]},
        "_origin": {"type": "text"},
        "_url": {"type": "text"},
        "_started_at": {"type": "timestamp"},
        "_ended_at": {"type": "timestamp"},
        "_error": {"type": "text"},
    }
    rebuild_props = {
        "_title": {"type": "text"},
        "_status": {"type": "select", "options": ["REBUILD", "APPLIED", "FAILED"]},
        "_reason": {"type": "text"},
        "_patch_summary": {"type": "text"},
        "_started_at": {"type": "timestamp"},
        "_ended_at": {"type": "timestamp"},
    }
    adapter_props = {
        "_title": {"type": "text"},
        "_status": {"type": "text"},
        "_origin": {"type": "text"},
    }
    page_props = {"_title": {"type": "text"}}
    snapshot_props = {
        "_title": {"type": "text"},
        "_kind": {"type": "select", "options": ["manual", "auto"]},
        "_reason": {
            "type": "select",
            "options": [
                "manual_freeze",
                "run_start",
                "run_success",
                "run_fail",
                "rebuild_enter",
                "rebuild_apply",
            ],
        },
        "_created_at": {"type": "timestamp"},
        "_pinned": {"type": "bool"},
        "_note": {"type": "text"},
        "_payload_ref": {"type": "text"},
        "_payload_digest": {"type": "text"},
        "_payload_size": {"type": "number"},
        "_idem": {"type": "text"},
    }

    schema_rows = [
        ("runs", "Runs", build_schema_json("runs", "Runs", "run", "_title", runs_props)),
        (
            "rebuilds",
            "Rebuilds",
            build_schema_json("rebuilds", "Rebuilds", "rebuild", "_title", rebuild_props),
        ),
        (
            "adapters",
            "Adapters",
            build_schema_json("adapters", "Adapters", "adapter", "_title", adapter_props),
        ),
        ("pages", "Pages", build_schema_json("pages", "Pages", "page", "_title", page_props)),
        (
            "snapshots",
            "Snapshots",
            build_schema_json("snapshots", "Snapshots", "snapshot", "_title", snapshot_props),
        ),
    ]
    cur.executemany("INSERT INTO schemas (schema_id, name, schema_json) VALUES (?, ?, ?)", schema_rows)

    runs_columns = ["_title", "_status", "_origin", "_url", "_started_at", "_ended_at"]
    rebuild_columns = ["_title", "_status", "_reason", "_patch_summary", "_started_at", "_ended_at"]
    adapter_columns = ["_title", "_status", "_origin"]
    page_columns = ["_title"]
    snapshot_columns = ["_kind", "_reason", "_pinned", "_note"]
    empty_filters = []
    failed_filters = [{"op": "eq", "key": "_status", "value": "FAILED"}]
    sort_started_desc = {"key": "_started_at", "dir": "desc"}
    sort_title_asc = {"key": "_title", "dir": "asc"}
    sort_created_desc = {"key": "created_at", "dir": "desc"}
    snapshot_auto_filters = [{"op": "eq", "key": "_kind", "value": "auto"}]
    snapshot_manual_filters = [{"op": "eq", "key": "_kind", "value": "manual"}]

    view_rows = [
        (
            "runs_all",
            "runs",
            "All Runs",
            "table",
            build_view_json(
                "runs_all", "runs", "All Runs", "table", runs_columns, empty_filters, sort_started_desc, 50
            ),
        ),
        (
            "runs_failed",
            "runs",
            "Failed Runs",
            "table",
            build_view_json(
                "runs_failed", "runs", "Failed Runs", "table", runs_columns, failed_filters, sort_started_desc, 50
            ),
        ),
        (
            "rebuilds_all",
            "rebuilds",
            "All Rebuilds",
            "table",
            build_view_json(
                "rebuilds_all",
                "rebuilds",
                "All Rebuilds",
                "table",
                rebuild_columns,
                empty_filters,
                sort_started_desc,
                50,
            ),
        ),
        (
            "adapters_all",
            "adapters",
            "All Adapters",
            "table",
            build_view_json(
                "adapters_all",
                "adapters",
                "All Adapters",
                "table",
                adapter_columns,
                empty_filters,
                sort_title_asc,
                50,
            ),
        ),
        (
            "pages_all",
            "pages",
            "All Pages",
            "table",
            build_view_json(
                "pages_all", "pages", "All Pages", "table", page_columns, empty_filters, sort_title_asc, 50
            ),
        ),
        (
            "snapshots_all",
            "snapshots",
            "All Snapshots",
            "table",
            build_view_json(
                "snapshots_all",
                "snapshots",
                "All Snapshots",
                "table",
                snapshot_columns,
                empty_filters,
                sort_created_desc,
                100,
            ),
        ),
        (
            "snapshots_auto",
            "snapshots",
            "Auto Snapshots",
            "table",
            build_view_json(
                "snapshots_auto",
                "snapshots",
                "Auto Snapshots",
                "table",
                snapshot_columns,
                snapshot_auto_filters,
                sort_created_desc,
                100,
            ),
        ),
        (
            "snapshots_manual",
            "snapshots",
            "Manual Snapshots",
            "table",
            build_view_json(
                "snapshots_manual",
                "snapshots",
                "Manual Snapshots",
                "table",
                snapshot_columns,
                snapshot_manual_filters,
                sort_created_desc,
                100,
            ),
        ),
    ]
    cur.executemany(
        "INSERT INTO views (view_id, schema_id, name, view_type, view_json) VALUES (?, ?, ?, ?, ?)",
        view_rows,
    )

    block_rows = []
    prop_rows = []
    page_id = "page_home"
    block_rows.append((page_id, "page", None, now_ms, now_ms, 0))
    prop_rows.append((page_id, "_title", "text", dump_canon(pages["title"])))

    position = 0
    for idx, text in enumerate(pages["paragraphs"], start=1):
        block_id = f"page_home_p{idx}"
        block_rows.append((block_id, "paragraph", page_id, now_ms, now_ms, position))
        prop_rows.append((block_id, "text", "text", dump_canon(text)))
        position += 1
    if pages.get("code"):
        block_id = "page_home_code"
        block_rows.append((block_id, "code", page_id, now_ms, now_ms, position))
        prop_rows.append((block_id, "language", "text", dump_canon(pages["code"]["language"])))
        prop_rows.append((block_id, "code", "text", dump_canon(pages["code"]["code"])))

    cur.executemany(
        "INSERT INTO blocks (id, type, parent_id, created_at, updated_at, position) VALUES (?, ?, ?, ?, ?, ?)",
        block_rows,
    )
    cur.executemany(
        "INSERT INTO properties (block_id, key, value_type, value_json) VALUES (?, ?, ?, ?)",
        prop_rows,
    )
    conn.commit()
    conn.close()


def write_template(root: pathlib.Path, spec):
    now_ms = int(time.time() * 1000)
    version = read_version(root)
    commit = read_git_sha(root)
    schema_version = latest_schema_version(root)

    tmpl_dir = root / "templates" / spec["id"]
    tmpl_dir.mkdir(parents=True, exist_ok=True)

    template_db = tmpl_dir / "template.db"
    if template_db.exists():
        template_db.unlink()
    create_template_db(template_db, spec["pages"], now_ms, schema_version)

    manifest = {
        "template_version": "0.1",
        "created_at_ms": now_ms,
        "app_version": version,
        "commit": commit,
        "name": spec["name"],
        "description": spec["description"],
        "entry_page_id": "page_home",
        "included": {
            "schemas": True,
            "views": True,
            "pages": True,
            "adapters": False,
            "runs": False,
            "rebuilds": False,
            "log_events": False,
            "snapshots": False,
            "payloads": False,
        },
        "safety": {
            "url_sanitized": True,
            "query_hash_removed": True,
            "sensitive_domain_warnings": [],
            "token_scan_findings": [],
        },
    }
    manifest_path = tmpl_dir / "manifest.json"
    manifest_path.write_text(dump_canon(manifest), encoding="utf-8")

    readme = [
        "# Integritellent Template (Safe)",
        "",
        f"Name: {spec['name']}",
        f"Description: {spec['description']}",
        "Entry page: page_home",
        "",
        "Included:",
        "- Schemas",
        "- Views",
        "- Pages (page/paragraph/code)",
        "",
        "Not included:",
        "- Runs / Rebuilds / Log events",
        "- Snapshots / Payloads",
        "- Session data (cookies/localStorage/tokens)",
        "",
        "Safety:",
        "- URLs are sanitized (query strings + hashes removed)",
        "- Token keyword scan is best-effort and non-blocking",
        "",
        "Import steps:",
        "1. Open Integritellent",
        "2. Settings -> Share -> Import Template...",
        "3. Select the .integritellent-template.zip",
        "4. Open the Start Here page",
        "",
    ]
    (tmpl_dir / "README_share.md").write_text("\n".join(readme), encoding="utf-8")
    share_card = [
        f"Integritellent template: {spec['name']}",
        "Safe-by-default: no runs/snapshots/sessions. URLs sanitized.",
        "Import: Settings -> Share -> Import Template...",
        "",
    ]
    (tmpl_dir / "share_card.txt").write_text("\n".join(share_card), encoding="utf-8")

    zip_name = f"{spec['id']}.integritellent-template.zip"
    zip_path = tmpl_dir / zip_name
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.write(manifest_path, "manifest.json")
        zf.write(template_db, "template.db")


def main():
    root = repo_root()
    templates = [
        {
            "id": "getting-started",
            "name": "Getting Started",
            "description": "Start here with the core workflow.",
            "pages": {
                "title": "Start Here",
                "paragraphs": [
                    "Welcome to Integritellent. This template captures the essentials.",
                    "Freeze before a context switch. Restore when resuming.",
                    "Use Runs and Rebuilds to keep an evidence chain for automation.",
                ],
                "code": {"language": "plaintext", "code": "Freeze -> Restore -> Continue"},
            },
        },
        {
            "id": "research-reading",
            "name": "Research Reading",
            "description": "Capture sources, claims, and follow-ups.",
            "pages": {
                "title": "Reading Workflow",
                "paragraphs": [
                    "Collect sources with a short summary and a confidence note.",
                    "Capture key claims and link them to evidence.",
                    "Add follow-ups or experiments to verify later.",
                ],
                "code": {"language": "markdown", "code": "- Source:\n- Claim:\n- Evidence:"},
            },
        },
        {
            "id": "demo-adapter",
            "name": "Adapter Demo",
            "description": "Notes for building and testing adapters.",
            "pages": {
                "title": "Adapter Checklist",
                "paragraphs": [
                    "Start with a stable URL and confirm the page fingerprint.",
                    "Use small, explicit locators and re-run after changes.",
                    "Freeze the workspace before rebuilding an adapter.",
                ],
                "code": {"language": "plaintext", "code": "locator -> action -> verify"},
            },
        },
    ]
    for tmpl in templates:
        write_template(root, tmpl)
    print("Templates written to templates/ (zip + README_share.md + share_card.txt).")


if __name__ == "__main__":
    main()
