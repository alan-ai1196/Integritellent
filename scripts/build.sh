#!/usr/bin/env bash
set -euo pipefail

build_dir="out/build-core"
config="Debug"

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
    *)
      echo "Unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cmake_bin="${CMAKE:-cmake}"
if [[ "$build_dir" = /* ]]; then
  build_dir_abs="$build_dir"
else
  build_dir_abs="${repo_root}/${build_dir}"
fi
cache_path="${build_dir_abs}/CMakeCache.txt"

if [[ ! -f "$cache_path" ]]; then
  echo "Build dir not found: ${build_dir_abs} (run configure.ps1 or configure.sh first)" >&2
  exit 1
fi

generator="$(grep '^CMAKE_GENERATOR:' "$cache_path" | head -n1 | cut -d= -f2- || true)"
if [[ -n "$generator" && "$generator" != Ninja* ]]; then
  echo "Unsupported generator '${generator}'. Official build path is Ninja-only." >&2
  exit 1
fi

configured_type="$(grep '^CMAKE_BUILD_TYPE:' "$cache_path" | head -n1 | cut -d= -f2- || true)"
if [[ -n "$configured_type" && "$configured_type" != "$config" ]]; then
  echo "Build dir '${build_dir}' was configured for '${configured_type}', not '${config}'. Re-run configure with --config ${config}." >&2
  exit 1
fi

"$cmake_bin" --build "${build_dir_abs}" --parallel
