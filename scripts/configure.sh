#!/usr/bin/env bash
set -euo pipefail

preset=""
build_dir="out/build-core"
config="Debug"
triplet=""
build_cef_shell="false"
fetch_cef="false"
skip_headless_shell="false"

usage() {
  cat <<'EOF'
Usage:
  bash ./scripts/configure.sh [--preset <name>]
  bash ./scripts/configure.sh [--build-dir <path>] [--config <Debug|Release>] [--build-cef-shell]

Options:
  --preset <name>         Configure preset name (preferred)
  --build-dir <path>      Legacy mapping input (maps to a preset)
  --config <name>         Debug or Release (default: Debug)
  --triplet <name>        Optional VCPKG_TARGET_TRIPLET override
  --build-cef-shell       Select CEF lane when using legacy mapping inputs
  --fetch-cef             Temporary AW_FETCH_CEF override (legacy)
  --skip-headless-shell   Temporary AW_BUILD_HEADLESS_SHELL=OFF override
  -h, --help              Show this help

Preset-first notes:
  - This script resolves to 'cmake --preset ...'.
  - Configure/build truth lives in CMakePresets.json.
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

resolve_configure_preset() {
  local cfg="$1"
  local lane="$2"
  case "${cfg}:${lane}" in
    Debug:core)
      echo "ninja-debug"
      ;;
    Release:core)
      echo "ninja-release"
      ;;
    Debug:cef)
      echo "ninja-debug-cef"
      ;;
    Release:cef)
      echo "ninja-release-cef"
      ;;
    *)
      echo "Unable to map config/lane to preset: ${cfg}:${lane}" >&2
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
    --triplet)
      triplet="$2"
      shift 2
      ;;
    --build-cef-shell)
      build_cef_shell="true"
      shift
      ;;
    --fetch-cef)
      fetch_cef="true"
      shift
      ;;
    --skip-headless-shell)
      skip_headless_shell="true"
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    --)
      shift
      break
      ;;
    -* )
      echo "Unknown argument: $1" >&2
      usage >&2
      exit 2
      ;;
    *)
      echo "Unexpected positional argument: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

if [[ -z "${VCPKG_ROOT:-}" && -z "${VCPKG_INSTALLATION_ROOT:-}" ]]; then
  echo "VCPKG_ROOT not set. Export VCPKG_ROOT to your vcpkg checkout root." >&2
  exit 1
fi

config="$(normalize_config "$config")"

if [[ -z "$preset" ]]; then
  lane="$(lane_from_build_dir "$build_dir")"
  if [[ -z "$lane" ]]; then
    lane="core"
  fi
  if [[ "$build_cef_shell" == "true" ]]; then
    lane="cef"
  fi
  preset="$(resolve_configure_preset "$config" "$lane")"
else
  if [[ "$build_cef_shell" == "true" || "$build_dir" != "out/build-core" ]]; then
    echo "warning: --preset is set; legacy mapping flags are ignored." >&2
  fi
fi

cmake_args=(--preset "$preset")

if [[ -n "$triplet" ]]; then
  cmake_args+=("-DVCPKG_TARGET_TRIPLET=$triplet")
fi

if [[ "$fetch_cef" == "true" ]]; then
  cmake_args+=("-DAW_FETCH_CEF=ON")
fi

if [[ "$skip_headless_shell" == "true" ]]; then
  cmake_args+=("-DAW_BUILD_HEADLESS_SHELL=OFF")
fi

echo "Configuring with preset: $preset"
cmake "${cmake_args[@]}"
