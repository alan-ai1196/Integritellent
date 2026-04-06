#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  bash ./scripts/fetch_cef.sh [--version <value>] [--dist <standard|minimal|client>] [--platform <value>] [--base-url <url>] [--expected-sha1 <sha1>] [--force]

Notes:
  - Metadata defaults come from scripts/cef_manifest.json.
  - This wrapper is Bash-first and delegates logic to scripts/fetch_cef.py.
EOF
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
  usage
  exit 0
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

python_bin="${PYTHON:-}"
if [[ -z "$python_bin" ]]; then
  if command -v python3 >/dev/null 2>&1; then
    python_bin="python3"
  elif command -v python >/dev/null 2>&1; then
    python_bin="python"
  else
    echo "python3/python not found. Install Python 3 and retry." >&2
    exit 1
  fi
fi

"$python_bin" "$repo_root/scripts/fetch_cef.py" "$@"
