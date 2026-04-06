#!/usr/bin/env bash
set -euo pipefail

mode=""
report_path=""

usage() {
  cat <<'EOF'
Usage:
  bash ./scripts/check_boundaries.sh <mode> [--report-path <path>]

Modes:
  --inventory-engine-cef-leak
  --enforce-engine-cef-leak
  --enforce-path-ownership
  --enforce-core-archive-independence
  --enforce-core-runner-cross-platform-paths
  --enforce-cross-platform-delete-semantics
  --enforce-build-graph-consistency
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --inventory-engine-cef-leak)
      mode="inventory_engine_cef_leak"
      shift
      ;;
    --enforce-engine-cef-leak)
      mode="enforce_engine_cef_leak"
      shift
      ;;
    --enforce-path-ownership)
      mode="enforce_path_ownership"
      shift
      ;;
    --enforce-core-archive-independence)
      mode="enforce_core_archive_independence"
      shift
      ;;
    --enforce-core-runner-cross-platform-paths)
      mode="enforce_core_runner_cross_platform_paths"
      shift
      ;;
    --enforce-cross-platform-delete-semantics)
      mode="enforce_cross_platform_delete_semantics"
      shift
      ;;
    --enforce-build-graph-consistency)
      mode="enforce_build_graph_consistency"
      shift
      ;;
    --report-path)
      if [[ $# -lt 2 ]]; then
        echo "--report-path requires a value" >&2
        exit 2
      fi
      report_path="$2"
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

if [[ -z "$mode" ]]; then
  echo "No mode provided" >&2
  usage >&2
  exit 2
fi

script_dir="${BASH_SOURCE[0]%/*}"
if [[ -z "$script_dir" || "$script_dir" == "$0" ]]; then
  script_dir="."
fi
repo_root="$(cd "$script_dir/.." && pwd -P)"
cd "$repo_root"

write_report() {
  local payload="$1"
  if [[ -n "$report_path" ]]; then
    local report_dir="${report_path%/*}"
    if [[ "$report_dir" != "$report_path" && -n "$report_dir" && "$report_dir" != "." ]]; then
      mkdir -p "$report_dir"
    fi
    printf '%s\n' "$payload" >"$report_path"
    echo "Inventory report written to $report_path"
  else
    printf '%s\n' "$payload"
  fi
}

collect_matches() {
  local -a paths=()
  while [[ $# -gt 0 && "$1" != "--" ]]; do
    paths+=("$1")
    shift
  done

  if [[ $# -eq 0 ]]; then
    echo "Internal error: missing -- separator for collect_matches" >&2
    return 2
  fi

  shift
  local -a patterns=("$@")
  local -a existing_paths=()
  local p
  for p in "${paths[@]}"; do
    if [[ -e "$p" ]]; then
      existing_paths+=("$p")
    fi
  done

  if [[ ${#existing_paths[@]} -eq 0 ]]; then
    return 1
  fi

  if command -v rg >/dev/null 2>&1; then
    local -a rg_args=(-n -S --no-messages)
    local pat
    for pat in "${patterns[@]}"; do
      rg_args+=(-e "$pat")
    done
    rg_args+=(
      --glob '!**/node_modules/**'
      --glob '!**/out/**'
      --glob '!.git/**'
    )

    local output rc
    set +e
    output="$(rg "${rg_args[@]}" "${existing_paths[@]}" 2>&1)"
    rc=$?
    set -e

    if [[ $rc -gt 1 ]]; then
      echo "$output" >&2
      return 2
    fi

    printf '%s' "$output"
    return "$rc"
  fi

  local combined_regex=""
  local pat
  for pat in "${patterns[@]}"; do
    if [[ -n "$combined_regex" ]]; then
      combined_regex+="|"
    fi
    combined_regex+="(${pat})"
  done

  local output rc
  set +e
  output="$(grep -RInE --exclude-dir=node_modules --exclude-dir=out -- "$combined_regex" "${existing_paths[@]}" 2>/dev/null)"
  rc=$?
  set -e

  if [[ $rc -gt 1 ]]; then
    echo "grep execution failed while scanning boundary patterns" >&2
    return 2
  fi

  printf '%s' "$output"
  return "$rc"
}

enforce_no_matches() {
  local failure_banner="$1"
  local success_banner="$2"
  shift 2

  local output rc
  set +e
  output="$(collect_matches "$@")"
  rc=$?
  set -e

  if [[ $rc -eq 0 ]]; then
    echo "$failure_banner"
    if [[ -n "$output" ]]; then
      printf '%s\n' "$output"
    fi
    return 1
  fi

  if [[ $rc -eq 1 ]]; then
    echo "$success_banner"
    return 0
  fi

  return 2
}

engine_cef_patterns=(
  '#include[[:space:]]+[<"]include/cef'
  'CefRefPtr'
  'CefBrowser'
  'CefClient'
  'CefApp'
  'cef_[A-Za-z0-9_]+'
)

engine_shell_boundary_patterns=(
  '#include[[:space:]]+[<"]include/cef'
  'CefRefPtr'
  'CefBrowser'
  'CefClient'
  'CefApp'
  'cef_[A-Za-z0-9_]+'
  '#include[[:space:]]+[<"]windows\.h[>"]'
  '#include[[:space:]]+[<"]shells/'
)

case "$mode" in
  inventory_engine_cef_leak)
    set +e
    inventory_output="$(collect_matches engine -- "${engine_cef_patterns[@]}")"
    inventory_rc=$?
    set -e

    if [[ $inventory_rc -eq 2 ]]; then
      exit 2
    fi

    report_payload="engine_cef_leak_inventory"
    if [[ $inventory_rc -eq 1 || -z "$inventory_output" ]]; then
      report_payload+=$'\nnone'
    else
      report_payload+=$'\n'
      report_payload+="$inventory_output"
    fi
    write_report "$report_payload"
    ;;

  enforce_engine_cef_leak)
    enforce_no_matches \
      "Engine CEF leak violations found:" \
      "Engine CEF leak check passed." \
      engine -- "${engine_cef_patterns[@]}"
    ;;

  enforce_path_ownership)
    enforce_no_matches \
      "Engine path ownership violations found:" \
      "Path ownership rules check passed." \
      engine -- "${engine_shell_boundary_patterns[@]}"

    retired_shell_paths=(
      "src/app/cef"
      "src/app/win"
      "src/app/main.cc"
      "src/runner/main.cc"
      "src/bridge/devtools_client.cc"
      "src/bridge/devtools_client.h"
    )

    existing_retired=()
    for retired_path in "${retired_shell_paths[@]}"; do
      if [[ -e "$retired_path" ]]; then
        existing_retired+=("$retired_path")
      fi
    done

    if [[ ${#existing_retired[@]} -gt 0 ]]; then
      echo "Retired src shell paths found:"
      printf '%s\n' "${existing_retired[@]}"
      exit 1
    fi

    retired_src_files=()
    if [[ -d src ]]; then
      while IFS= read -r src_file; do
        retired_src_files+=("$src_file")
      done < <(find src -type f ! -name '.gitkeep')
    fi

    if [[ ${#retired_src_files[@]} -gt 0 ]]; then
      echo "Retired src ownership violations found:"
      printf '%s\n' "${retired_src_files[@]}"
      exit 1
    fi

    echo "Path ownership rules check passed."
    ;;

  enforce_core_archive_independence)
    core_archive_patterns=(
      'CefZipDirectory'
      'CefZipReader'
      'CefStreamReader'
    )
    enforce_no_matches \
      "Core archive independence violations found:" \
      "Core archive independence check passed." \
      engine tools/runner-core tools/runner-common -- "${core_archive_patterns[@]}"
    ;;

  enforce_core_runner_cross_platform_paths)
    core_runner_patterns=(
      '#include[[:space:]]+[<"]windows\.h[>"]'
    )
    enforce_no_matches \
      "Core runner cross-platform violations found:" \
      "Core runner cross-platform check passed." \
      tools/runner-core tools/runner-common -- "${core_runner_patterns[@]}"
    ;;

  enforce_cross_platform_delete_semantics)
    delete_semantics_patterns=(
      'prefer_recycle_bin'
      'SHFileOperationW'
      'FOF_ALLOWUNDO'
      'move path to recycle bin'
    )
    enforce_no_matches \
      "Cross-platform delete semantic violations found:" \
      "Cross-platform delete semantic check passed." \
      engine tools/runner-core tools/runner-common -- "${delete_semantics_patterns[@]}"
    ;;

  enforce_build_graph_consistency)
    cmake_file="CMakeLists.txt"
    preset_file="CMakePresets.json"
    core_workflow_file=".github/workflows/core-headless.yml"
    e2e_workflow_file=".github/workflows/e2e.yml"

    if [[ ! -f "$cmake_file" || ! -f "$preset_file" || ! -f "$core_workflow_file" || ! -f "$e2e_workflow_file" ]]; then
      echo "Build graph consistency check failed: required files are missing" >&2
      exit 1
    fi

    cmake_text="$(cat "$cmake_file")"
    preset_text="$(cat "$preset_file")"
    core_workflow_text="$(cat "$core_workflow_file")"
    e2e_workflow_text="$(cat "$e2e_workflow_file")"

    required_cmake_fragments=(
      'option(AW_BUILD_CEF_SHELL'
      'option(AW_BUILD_HEADLESS_SHELL'
      'add_executable(IntegritellentRunnerCore'
      'if (AW_BUILD_CEF_SHELL AND AW_CEF_AVAILABLE)'
    )

    missing=()
    for fragment in "${required_cmake_fragments[@]}"; do
      if [[ "$cmake_text" != *"$fragment"* ]]; then
        missing+=("$fragment")
      fi
    done

    if [[ "$cmake_text" == *'message(FATAL_ERROR "CEF not found'* ]]; then
      echo "Build graph consistency check failed: unconditional CEF fatal remains in CMakeLists.txt"
      exit 1
    fi

    forbidden_core_fragments=(
      '
${AW_ROOT_DIR}/src'
      'src/store/'
      'src/integrations/'
      'src/audit/'
      'src/util/'
      'src/bridge/'
      'src/app/cef/'
      'src/app/win/'
      'src/app/main.cc'
      'src/runner/main.cc'
      'src/bridge/devtools_client'
    )

    if [[ "$cmake_text" == *'add_executable(IntegritellentRunnerCore'* ]]; then
      for fragment in "${forbidden_core_fragments[@]}"; do
        if [[ "$cmake_text" == *"$fragment"* ]]; then
          echo "Build graph consistency check failed: retired src path remains in CMakeLists.txt: $fragment"
          exit 1
        fi
      done
    fi

    if [[ ${#missing[@]} -gt 0 ]]; then
      echo "Build graph consistency check failed. Missing fragments:"
      printf '%s\n' "${missing[@]}"
      exit 1
    fi

    required_preset_fragments=(
      '"generator": "Ninja"'
      '"name": "ninja-debug"'
      '"name": "ninja-release"'
      '"AW_BUILD_CEF_SHELL": "OFF"'
      '"AW_BUILD_HEADLESS_SHELL": "ON"'
    )

    missing_presets=()
    for fragment in "${required_preset_fragments[@]}"; do
      if [[ "$preset_text" != *"$fragment"* ]]; then
        missing_presets+=("$fragment")
      fi
    done

    if [[ "$preset_text" == *'"generator": "Visual Studio'* ]]; then
      echo "Build graph consistency check failed: Visual Studio generator preset remains in CMakePresets.json"
      exit 1
    fi

    if [[ ${#missing_presets[@]} -gt 0 ]]; then
      echo "Build graph consistency check failed. Missing preset fragments:"
      printf '%s\n' "${missing_presets[@]}"
      exit 1
    fi

    required_core_workflow_fragments=(
      'windows-latest'
      'ubuntu-latest'
      'macos-latest'
      'out/build-core'
      'IntegritellentRunnerCore'
    )

    missing_core_workflow=()
    for fragment in "${required_core_workflow_fragments[@]}"; do
      if [[ "$core_workflow_text" != *"$fragment"* ]]; then
        missing_core_workflow+=("$fragment")
      fi
    done

    if [[ ${#missing_core_workflow[@]} -gt 0 ]]; then
      echo "Build graph consistency check failed. Missing core workflow fragments:"
      printf '%s\n' "${missing_core_workflow[@]}"
      exit 1
    fi

    required_e2e_workflow_fragments=(
      "vars.AW_ENABLE_CEF_E2E == 'true'"
      'out/build-cef'
      '--preset ninja-release-cef'
    )

    missing_e2e_workflow=()
    for fragment in "${required_e2e_workflow_fragments[@]}"; do
      if [[ "$e2e_workflow_text" != *"$fragment"* ]]; then
        missing_e2e_workflow+=("$fragment")
      fi
    done

    if [[ ${#missing_e2e_workflow[@]} -gt 0 ]]; then
      echo "Build graph consistency check failed. Missing optional CEF workflow fragments:"
      printf '%s\n' "${missing_e2e_workflow[@]}"
      exit 1
    fi

    echo "Build graph consistency check passed."
    ;;

  *)
    echo "Internal error: unsupported mode '$mode'" >&2
    exit 2
    ;;
esac