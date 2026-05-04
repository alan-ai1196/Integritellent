import json
import pathlib
import subprocess
import time
import uuid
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


def build_layout(spec, now_ms):
    tabs = []
    for idx, tab in enumerate(spec["tabs"]):
        tab_id = tab.get("id") or str(uuid.uuid4())
        tab["id"] = tab_id
        tabs.append(
            {
                "tab_id": tab_id,
                "title_last": tab.get("title", ""),
                "color": tab.get("color", "#94a3b8"),
                "resume_state": "unloaded",
                "position": idx,
            }
        )

    panes = []
    for pane_idx, pane in enumerate(spec["panes"]):
        pane_id = str(uuid.uuid4())
        tab_index = pane.get("tab_index", 0)
        tab_id = tabs[min(tab_index, len(tabs) - 1)]["tab_id"] if tabs else ""
        panes.append(
            {
                "pane_id": pane_id,
                "tab_id": tab_id,
                "x": pane.get("x", 40),
                "y": pane.get("y", 40),
                "w": pane.get("w", 420),
                "h": pane.get("h", 280),
                "z_index": pane.get("z", pane_idx),
                "is_focused": pane_idx == 0,
            }
        )

    layout = {
        "layout_version": "workbench_v0",
        "exported_at_ms": now_ms,
        "workspace": {"name": spec["name"]},
        "tabs": tabs,
        "panes": panes,
    }
    return layout


def write_template(root: pathlib.Path, spec):
    now_ms = int(time.time() * 1000)
    version = read_version(root)
    commit = read_git_sha(root)

    tmpl_dir = root / "templates" / spec["id"]
    tmpl_dir.mkdir(parents=True, exist_ok=True)
    legacy_db = tmpl_dir / "template.db"
    if legacy_db.exists():
        legacy_db.unlink()

    layout = build_layout(spec, now_ms)
    layout_path = tmpl_dir / "layout.json"
    layout_path.write_text(dump_canon(layout), encoding="utf-8")

    manifest = {
        "template_version": "0.2",
        "layout_version": "workbench_v0",
        "created_at_ms": now_ms,
        "app_version": version,
        "commit": commit,
        "name": spec["name"],
        "description": spec["description"],
        "workspace_name": spec["name"],
        "template_kind": "template_release_projection",
        "template_promotion_state": "published",
        "source_workspace_ref": f"template.{spec['id']}",
        "source_asset_ref": None,
        "source_revision_ref": None,
        "narrative_refs": ["README_share.md", "share_card.txt"],
        "readme_ref": "README_share.md",
        "share_card_ref": "share_card.txt",
        "tab_count": len(layout["tabs"]),
        "pane_count": len(layout["panes"]),
        "included": {
            "urls": False,
            "scroll": False,
            "screenshot": False,
            "mhtml": False,
        },
        "safety": {"url_sanitized": False, "query_hash_removed": False},
    }
    manifest_path = tmpl_dir / "manifest.json"
    manifest_path.write_text(dump_canon(manifest), encoding="utf-8")

    readme = [
        "# Integritellent Template",
        "",
        f"Name: {spec['name']}",
        f"Description: {spec['description']}",
        "",
        "Includes:",
        "- Canvas layout payload (legacy tabs/panes format for compatibility)",
        "- URLs: no",
        "- Scroll: no",
        "- Screenshot: no",
        "- MHTML: no",
        "",
        "Import:",
        "- Settings -> Share Defaults -> Import Template...",
        "",
    ]
    (tmpl_dir / "README_share.md").write_text("\n".join(readme), encoding="utf-8")

    share_card = [
        f"Integritellent template: {spec['name']}",
        "Desktop layout payload (legacy-compatible tabs/panes format).",
        "Privacy defaults: URL/content export disabled.",
        "Import: Settings -> Share Defaults -> Import Template...",
        "",
    ]
    (tmpl_dir / "share_card.txt").write_text("\n".join(share_card), encoding="utf-8")

    zip_name = f"{spec['id']}.integritellent-template.zip"
    zip_path = tmpl_dir / zip_name
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.write(manifest_path, "manifest.json")
        zf.write(layout_path, "layout.json")
        zf.write(tmpl_dir / "README_share.md", "README_share.md")
        zf.write(tmpl_dir / "share_card.txt", "share_card.txt")


def main():
    root = repo_root()
    templates = [
        {
            "id": "getting-started",
            "name": "Getting Started",
            "description": "Start here with the core workflow.",
            "tabs": [
                {"title": "Start Here", "color": "#f97316"},
                {"title": "Workbench Tips", "color": "#22c55e"},
            ],
            "panes": [
                {"tab_index": 0, "x": 40, "y": 40, "w": 420, "h": 280, "z": 1},
                {"tab_index": 1, "x": 520, "y": 120, "w": 420, "h": 280, "z": 2},
            ],
        },
        {
            "id": "research-reading",
            "name": "Research Reading",
            "description": "Capture sources, claims, and follow-ups.",
            "tabs": [
                {"title": "Sources", "color": "#38bdf8"},
                {"title": "Claims", "color": "#a855f7"},
                {"title": "Follow-ups", "color": "#f59e0b"},
            ],
            "panes": [
                {"tab_index": 0, "x": 40, "y": 40, "w": 380, "h": 240, "z": 1},
                {"tab_index": 1, "x": 460, "y": 80, "w": 380, "h": 240, "z": 2},
                {"tab_index": 2, "x": 240, "y": 320, "w": 420, "h": 260, "z": 3},
            ],
        },
    ]
    for tmpl in templates:
        write_template(root, tmpl)
    print("Templates written to templates/ (zip + README_share.md + share_card.txt).")


if __name__ == "__main__":
    main()
