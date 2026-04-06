#!/usr/bin/env bash
set -euo pipefail

preset=""
build_dir="out/build-core"
config="Debug"

usage() {
  cat <<'EOF'
Usage:
  bash ./scripts/build.sh [--preset <build-preset>]
  bash ./scripts/build.sh [--build-dir <path>] [--config <Debug|Release>]

Options:
  --preset <name>     Build preset name (preferred)
  --build-dir <path>  Legacy mapping input (maps to a build preset)
  --config <name>     Debug or Release (default: Debug)
  -h, --help          Show this help

Preset-first notes:
  - This script resolves to 'cmake --build --preset ...'.
  - Build truth lives in CMakePresets.json.
EOF
}

normalize_config() {
  case "${1,,}" in
    debug)
      echo "Debug"
      ;;
    release)
      echo "Release"
      ;;
    *)
      echo "Unsupported config: $1 (expected Debug or Release)" >&2
      exit 2
      ;;
  esac
}

lane_from_build_dir() {
  local value="$1"
  case "$value" in
    *build-cef*|*ninja-debug-cef*|*ninja-release-cef*)
      echo "cef"
      ;;
    *build-core*|*ninja-debug*|*ninja-release*)
      echo "core"
      ;;
    *)
      echo ""
      ;;
  esac
}

resolve_build_preset() {
  local cfg="$1"
  local lane="$2"
  case "${cfg}:${lane}" in
    Debug:core)
      echo "ninja-build-debug"
      ;;
    Release:core)
      echo "ninja-build-release"
      ;;
    Debug:cef)
      echo "ninja-build-debug-cef"
      ;;
    Release:cef)
      echo "ninja-build-release-cef"
      ;;
    *)
      echo "Unable to map config/lane to build preset: ${cfg}:${lane}" >&2
      exit 2
      ;;
  esac
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --preset)
      preset="$2"
      shift 2
      ;;
    --build-dir)
      build_dir="$2"
      shift 2
      ;;
    --config)
      config="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    --)
      shift
      break
      ;;
    *)
      echo "Unknown argument: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

config="$(normalize_config "$config")"

if [[ -z "$preset" ]]; then
  lane="$(lane_from_build_dir "$build_dir")"
  if [[ -z "$lane" ]]; then
    lane="core"
  fi
  preset="$(resolve_build_preset "$config" "$lane")"
else
  if [[ "$build_dir" != "out/build-core" || "$config" != "Debug" ]]; then
    echo "warning: --preset is set; legacy mapping flags are ignored." >&2
  fi
fi

echo "Building with preset: $preset"
cmake --build --preset "$preset"
