param(
  [string]$BuildDir = "out/build",
  [string]$Triplet = "x64-windows",
  [switch]$BuildCefShell,
  [switch]$FetchCef,
  [switch]$SkipHeadlessShell
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

function Resolve-CMake {
  $cmd = Get-Command cmake -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }

  $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\\Installer\\vswhere.exe"
  if (Test-Path $vswhere) {
    $vsInstall = & $vswhere -latest -products * -property installationPath 2>$null
    if ($vsInstall) {
      $cmake = Join-Path $vsInstall "Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe"
      if (Test-Path $cmake) { return $cmake }
    }
  }

  throw "cmake not found. Install CMake or ensure it is on PATH."
}

$root = Resolve-RepoRoot
$cmake = Resolve-CMake
$cefRoot = Join-Path $root "third_party\\cef"

$vcpkgRoot = $env:VCPKG_ROOT
if (-not $vcpkgRoot) { $vcpkgRoot = $env:VCPKG_INSTALLATION_ROOT }
if (-not $vcpkgRoot) {
  throw "VCPKG_ROOT not set. Set VCPKG_ROOT env var to your vcpkg checkout root."
}

$toolchain = Join-Path $vcpkgRoot "scripts\\buildsystems\\vcpkg.cmake"
if (-not (Test-Path $toolchain)) { throw "vcpkg toolchain not found: $toolchain" }

$absBuild = Join-Path $root $BuildDir
New-Item -ItemType Directory -Force -Path $absBuild | Out-Null
$cmakeArgs = @(
  "-S", $root,
  "-B", $absBuild,
  "-A", "x64",
  "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
  "-DVCPKG_TARGET_TRIPLET=$Triplet",
  "-DAW_BUILD_CEF_SHELL=$(if ($BuildCefShell) { 'ON' } else { 'OFF' })",
  "-DAW_FETCH_CEF=$(if ($FetchCef) { 'ON' } else { 'OFF' })",
  "-DAW_BUILD_HEADLESS_SHELL=$(if ($SkipHeadlessShell) { 'OFF' } else { 'ON' })"
)

if (Test-Path (Join-Path $cefRoot "include\\cef_version.h")) {
  $cmakeArgs += "-DAW_CEF_ROOT=$cefRoot"
} elseif ($BuildCefShell) {
  Write-Warning "CEF not found at $cefRoot. Configure will continue, but CEF shell targets will be skipped."
}

& $cmake @cmakeArgs
