# libsodium Overlay Port

Purpose
- Keep macOS dependency resolution inside vcpkg for CI.
- Avoid Homebrew bootstrap in workflow for autoconf/automake/libtool.

Upstream Source
- Port copied from microsoft/vcpkg baseline commit: 14bb451131ccf6be50a63a8d9dfe7980e46b5958
- Files mirrored from upstream port:
  - portfile.cmake
  - vcpkg.json
  - 001-mingw-i386.patch
  - sodiumConfig.cmake.in

Local Delta
- portfile.cmake:
  - In non-Windows path, vcpkg_configure_make call intentionally does not pass AUTOCONFIG.
  - Reason: prevent host autoconf bootstrap requirement on macOS CI runners.

Workflow Wiring
- .github/workflows/core-headless.yml sets VCPKG_OVERLAY_PORTS only for macOS Setup vcpkg step.
- Linux and Windows continue to resolve ports from upstream baseline only.

Maintenance Rules
- Keep this overlay minimal and scoped to this one behavior.
- On vcpkg baseline bump:
  1. Re-copy upstream libsodium port files from the new baseline.
  2. Re-apply only the minimal local delta above.
  3. Run core-headless workflow and verify all three platforms pass.
- If upstream fixes this behavior, remove this overlay and delete workflow overlay wiring.
