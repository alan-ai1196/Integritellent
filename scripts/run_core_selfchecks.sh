#!/usr/bin/env bash
set -euo pipefail

runner_bin=""
out_root="out/core-selfchecks"

usage() {
  cat <<'EOF'
Usage:
  bash ./scripts/run_core_selfchecks.sh [--runner-bin <path>] [--out-root <path>]
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --runner-bin)
      if [[ $# -lt 2 ]]; then
        echo "--runner-bin requires a value" >&2
        exit 2
      fi
      runner_bin="$2"
      shift 2
      ;;
    --out-root)
      if [[ $# -lt 2 ]]; then
        echo "--out-root requires a value" >&2
        exit 2
      fi
      out_root="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

script_dir="${BASH_SOURCE[0]%/*}"
if [[ -z "$script_dir" || "$script_dir" == "$0" ]]; then
  script_dir="."
fi
repo_root="$(cd "$script_dir/.." && pwd -P)"

resolve_path() {
  local path="$1"
  if [[ "$path" = /* || "$path" =~ ^[A-Za-z]:[\\/] ]]; then
    printf '%s' "$path"
  else
    printf '%s' "$repo_root/$path"
  fi
}

resolve_runner() {
  local requested="$1"
  if [[ -n "$requested" ]]; then
    local candidate
    candidate="$(resolve_path "$requested")"
    if [[ ! -f "$candidate" ]]; then
      echo "Runner binary not found: $candidate" >&2
      exit 1
    fi
    printf '%s' "$candidate"
    return
  fi

  local -a candidates=(
    "out/ninja-debug/bin/Debug/IntegritellentRunnerCore.exe"
    "out/build-core/bin/Debug/IntegritellentRunnerCore.exe"
    "out/build-core/bin/Release/IntegritellentRunnerCore.exe"
    "out/build-core/bin/Debug/IntegritellentRunnerCore"
    "out/build-core/bin/Release/IntegritellentRunnerCore"
  )

  local rel
  for rel in "${candidates[@]}"; do
    local candidate
    candidate="$(resolve_path "$rel")"
    if [[ -f "$candidate" ]]; then
      printf '%s' "$candidate"
      return
    fi
  done

  echo "No IntegritellentRunnerCore binary found in known output paths." >&2
  exit 1
}

runner="$(resolve_runner "$runner_bin")"
out_path="$(resolve_path "$out_root")"
mkdir -p "$out_path"

echo "Using core runner: $runner"
echo "Writing selfcheck outputs to: $out_path"

checks=(
  "--headless-shell-selfcheck:headless"
  "--plugin-selfcheck:plugin"
  "--capability-registry-selfcheck:capability"
  "--policy-decision-selfcheck:policy"
  "--storage-gc-selfcheck:storage_gc"
  "--env-isolation-selfcheck:env_isolation"
  "--world-state-selfcheck:world_state"
  "--world-events-selfcheck:world_events"
  "--share-selfcheck:share"
  "--snapshot-selfcheck:snapshot"
  "--contract-semantics-selfcheck:contract_semantics"
)

for entry in "${checks[@]}"; do
  flag="${entry%%:*}"
  dir="${entry#*:}"
  target_dir="$out_path/$dir"
  mkdir -p "$target_dir"

  echo "Running $flag..."
  "$runner" "$flag" "--out-dir=$target_dir"
done

echo "Core selfcheck suite completed successfully."
