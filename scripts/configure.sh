#!/usr/bin/env bash
set -euo pipefail

build_dir="out/build-core"
config="Debug"
required_cmake_version="3.25.0"
triplet="${VCPKG_TARGET_TRIPLET:-}"
build_cef_shell="OFF"
fetch_cef="OFF"
build_headless_shell="ON"

version_ge() {
  local current="$1"
  local required="$2"
  local i
  local current_parts required_parts

  IFS='.' read -r -a current_parts <<< "$current"
  IFS='.' read -r -a required_parts <<< "$required"

  for i in 0 1 2; do
    local c="${current_parts[$i]:-0}"
    local r="${required_parts[$i]:-0}"
    if (( c > r )); then
      return 0
    fi
    if (( c < r )); then
      return 1
    fi
  done
  return 0
}

while [[ $# -gt 0 ]]; do
  case "$1" in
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
      build_cef_shell="ON"
      shift
      ;;
    --fetch-cef)
      fetch_cef="ON"
      shift
      ;;
    --skip-headless-shell)
      build_headless_shell="OFF"
      shift
      ;;
    *)
      echo "Unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

if [[ -z "${VCPKG_ROOT:-}" && -z "${VCPKG_INSTALLATION_ROOT:-}" ]]; then
  echo "VCPKG_ROOT not set. Export VCPKG_ROOT to your vcpkg checkout root." >&2
  exit 1
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cmake_bin="${CMAKE:-cmake}"
cmake_version="$($cmake_bin --version | head -n1 | awk '{print $3}')"
if [[ -z "$cmake_version" ]]; then
  echo "failed to detect CMake version via '$cmake_bin --version'" >&2
  exit 1
fi
if ! version_ge "$cmake_version" "$required_cmake_version"; then
  echo "CMake ${cmake_version} is too old. Minimum required is ${required_cmake_version}." >&2
  exit 1
fi
vcpkg_root="${VCPKG_ROOT:-${VCPKG_INSTALLATION_ROOT}}"
toolchain="${vcpkg_root}/scripts/buildsystems/vcpkg.cmake"
cef_root="${repo_root}/third_party/cef"

if [[ "$build_dir" = /* ]]; then
  build_dir_abs="$build_dir"
else
  build_dir_abs="${repo_root}/${build_dir}"
fi

cache_path="${build_dir_abs}/CMakeCache.txt"
if [[ -f "$cache_path" ]]; then
  existing_generator="$(grep '^CMAKE_GENERATOR:' "$cache_path" | head -n1 | cut -d= -f2- || true)"
  if [[ -n "$existing_generator" && "$existing_generator" != Ninja* ]]; then
    echo "warning: build dir '${build_dir_abs}' was configured with '${existing_generator}'. Resetting it to the official Ninja-only path." >&2
    rm -rf "$build_dir_abs"
  fi
fi

if [[ -z "$triplet" ]]; then
  case "$(uname -s)" in
    Darwin)
      if [[ "$(uname -m)" == "arm64" ]]; then
        triplet="arm64-osx"
      else
        triplet="x64-osx"
      fi
      ;;
    Linux)
      triplet="x64-linux"
      ;;
    *)
      triplet="x64-windows"
      ;;
  esac
fi

mkdir -p "$build_dir_abs"

cmake_args=(
  -S "$repo_root"
  -B "$build_dir_abs"
  -G Ninja
  -DCMAKE_BUILD_TYPE="$config"
  -DCMAKE_TOOLCHAIN_FILE="$toolchain"
  -DVCPKG_TARGET_TRIPLET="$triplet"
  -DAW_BUILD_CEF_SHELL="$build_cef_shell"
  -DAW_FETCH_CEF="$fetch_cef"
  -DAW_BUILD_HEADLESS_SHELL="$build_headless_shell"
)

if [[ -f "${cef_root}/include/cef_version.h" ]]; then
  cmake_args+=("-DAW_CEF_ROOT=${cef_root}")
elif [[ "$build_cef_shell" == "ON" ]]; then
  echo "warning: CEF not found at ${cef_root}; CEF shell targets will be skipped." >&2
fi

"$cmake_bin" "${cmake_args[@]}"
