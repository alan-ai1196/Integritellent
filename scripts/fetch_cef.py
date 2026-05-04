#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import tarfile
import urllib.request
from pathlib import Path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Fetch and validate CEF binary distribution")
    parser.add_argument("--version", default="", help="CEF version override")
    parser.add_argument("--dist", choices=["standard", "minimal", "client"], default="", help="Distribution kind override")
    parser.add_argument("--platform", default="", help="CEF platform override")
    parser.add_argument("--base-url", default="", help="CEF base URL override")
    parser.add_argument("--expected-sha256", default="", help="SHA256 override")
    parser.add_argument("--expected-sha1", default="", help="SHA1 override")
    parser.add_argument("--force", action="store_true", help="Force re-download even when third_party/cef exists")
    return parser.parse_args()


def load_manifest(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as handle:
        return json.load(handle)


def resolve_defaults(manifest: dict, args: argparse.Namespace) -> tuple[str, str, str, str]:
    defaults = manifest.get("default", {})
    version = args.version or defaults.get("version", "")
    dist = args.dist or defaults.get("dist", "standard")
    platform = args.platform or defaults.get("platform", "windows64")
    base_url = args.base_url or manifest.get("base_url", "")

    if not version:
        raise RuntimeError("CEF version is not configured. Set --version or scripts/cef_manifest.json default.version")
    if not base_url:
        raise RuntimeError("CEF base URL is not configured. Set --base-url or scripts/cef_manifest.json base_url")

    return version, dist, platform, base_url


def lookup_artifact(manifest: dict, version: str, dist: str, platform: str) -> dict | None:
    for artifact in manifest.get("artifacts", []):
        if artifact.get("version") == version and artifact.get("dist") == dist and artifact.get("platform") == platform:
            return artifact
    return None


def hash_file(path: Path, algorithm: str) -> str:
    digest = hashlib.new(algorithm)
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def resolve_expected_hashes(args: argparse.Namespace, artifact: dict | None) -> tuple[str, str]:
    expected_sha256 = args.expected_sha256.strip().lower()
    expected_sha1 = args.expected_sha1.strip().lower()

    if artifact:
        if not expected_sha256 and artifact.get("sha256"):
            expected_sha256 = str(artifact["sha256"]).strip().lower()
        if not expected_sha1 and artifact.get("sha1"):
            expected_sha1 = str(artifact["sha1"]).strip().lower()

    if not expected_sha256 and not expected_sha1:
        raise RuntimeError(
            "No checksum configured for CEF artifact. Provide --expected-sha256/--expected-sha1 "
            "or set scripts/cef_manifest.json artifacts[].sha256/sha1"
        )

    return expected_sha256, expected_sha1


def safe_extract_tar(archive: tarfile.TarFile, destination: Path) -> None:
    destination = destination.resolve()
    for member in archive.getmembers():
        if member.issym() or member.islnk():
            raise RuntimeError(f"Refusing to extract link entry from archive: {member.name}")

        target_path = (destination / member.name).resolve()
        try:
            target_path.relative_to(destination)
        except ValueError as exc:
            raise RuntimeError(f"Archive entry escapes extraction root: {member.name}") from exc

    archive.extractall(destination)


def main() -> int:
    args = parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    manifest_path = repo_root / "scripts" / "cef_manifest.json"
    manifest = load_manifest(manifest_path)

    version, dist, platform, base_url = resolve_defaults(manifest, args)
    artifact = lookup_artifact(manifest, version, dist, platform)
    expected_sha256, expected_sha1 = resolve_expected_hashes(args, artifact)

    cef_dir = repo_root / "third_party" / "cef"
    if not args.force and (cef_dir / "include" / "cef_version.h").exists():
        print(f"CEF already present: {cef_dir}")
        return 0

    downloads_dir = repo_root / "third_party" / "_downloads"
    downloads_dir.mkdir(parents=True, exist_ok=True)

    suffix = ""
    if dist == "minimal":
        suffix = "_minimal"
    elif dist == "client":
        suffix = "_client"

    archive_name = f"cef_binary_{version}_{platform}{suffix}.tar.bz2"
    archive_url = f"{base_url.rstrip('/')}/{archive_name}"
    archive_path = downloads_dir / archive_name

    print(f"Downloading: {archive_url}")
    urllib.request.urlretrieve(archive_url, archive_path)

    if expected_sha256:
        actual_sha256 = hash_file(archive_path, "sha256").lower()
        if actual_sha256 != expected_sha256:
            raise RuntimeError(f"SHA256 mismatch for {archive_name}. expected={expected_sha256} actual={actual_sha256}")
        print(f"SHA256 OK: {actual_sha256}")

    if expected_sha1:
        actual_sha1 = hash_file(archive_path, "sha1").lower()
        if actual_sha1 != expected_sha1:
            raise RuntimeError(f"SHA1 mismatch for {archive_name}. expected={expected_sha1} actual={actual_sha1}")
        print(f"SHA1 OK: {actual_sha1}")

    extract_root = repo_root / "third_party" / "_cef_extract"
    if extract_root.exists():
        shutil.rmtree(extract_root)
    extract_root.mkdir(parents=True, exist_ok=True)

    print(f"Extracting to: {extract_root}")
    with tarfile.open(archive_path, "r:*") as archive:
        safe_extract_tar(archive, extract_root)

    extracted_dirs = [path for path in extract_root.iterdir() if path.is_dir()]
    if not extracted_dirs:
        raise RuntimeError(f"Extraction failed: no directory found in {extract_root}")

    extracted_dir = extracted_dirs[0]
    if cef_dir.exists():
        shutil.rmtree(cef_dir)
    shutil.move(str(extracted_dir), str(cef_dir))

    required_files = [
        "include/cef_version.h",
        "cmake/cef_variables.cmake",
    ]
    if artifact and artifact.get("required_files"):
        required_files = [str(value) for value in artifact["required_files"]]

    missing = []
    for rel in required_files:
        candidate = cef_dir / rel
        if not candidate.exists():
            missing.append(rel)

    if missing:
        raise RuntimeError("CEF structure check failed. Missing: " + ", ".join(missing))

    print(f"CEF ready: {cef_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
