param(
  [string]$BuildDir = "out/build-core",
  [ValidateSet("Debug", "Release")]
  [string]$Config = "Debug",
  [string]$Triplet = "",
  [switch]$BuildCefShell,
  [switch]$FetchCef,
  [switch]$SkipHeadlessShell
)

$ErrorActionPreference = "Stop"
$MinimumCMakeVersion = [Version]"3.25.0"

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

function Assert-MinimumCMakeVersion {
  param(
    [string]$CMakePath,
    [Version]$MinimumVersion
  )

  $versionLine = (& $CMakePath --version | Select-Object -First 1)
  if ($LASTEXITCODE -ne 0) {
    throw "failed to query CMake version via '$CMakePath'"
  }
  if ($versionLine -notmatch 'cmake version ([0-9]+\.[0-9]+\.[0-9]+)') {
    throw "unable to parse CMake version from: $versionLine"
  }

  $detected = [Version]$Matches[1]
  if ($detected -lt $MinimumVersion) {
    throw "CMake $detected is too old. Minimum required is $MinimumVersion."
  }
}

function Resolve-Ninja {
  $cmd = Get-Command ninja -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }

  $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\\Installer\\vswhere.exe"
  if (Test-Path $vswhere) {
    $vsInstall = & $vswhere -latest -products * -property installationPath 2>$null
    if ($vsInstall) {
      $ninja = Join-Path $vsInstall "Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\Ninja\\ninja.exe"
      if (Test-Path $ninja) { return $ninja }
    }
  }

  throw "ninja not found. Install Ninja or ensure it is on PATH."
}

function Resolve-VsDevCmd {
  $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\\Installer\\vswhere.exe"
  if (-not (Test-Path $vswhere)) {
    throw "vswhere not found. Install Visual Studio Build Tools."
  }
  $vsInstall = & $vswhere -latest -products * -property installationPath 2>$null
  if (-not $vsInstall) {
    throw "Visual Studio installation not found."
  }
  $devCmd = Join-Path $vsInstall "Common7\\Tools\\VsDevCmd.bat"
  if (-not (Test-Path $devCmd)) {
    throw "VsDevCmd.bat not found: $devCmd"
  }
  return $devCmd
}

function Import-MSVCEnvironment {
  if (-not $IsWindows) { return }
  if ($env:VCINSTALLDIR) { return }

  $devCmd = Resolve-VsDevCmd
  $setOutput = & cmd.exe /d /s /c "`"$devCmd`" -arch=x64 -host_arch=x64 >nul && set"
  if ($LASTEXITCODE -ne 0) {
    throw "Failed to import MSVC environment from $devCmd"
  }
  foreach ($line in $setOutput) {
    $parts = $line -split "=", 2
    if ($parts.Length -eq 2) {
      Set-Item -Path "Env:$($parts[0])" -Value $parts[1]
    }
  }
}

function Resolve-Triplet {
  param([string]$Override)
  if ($Override) { return $Override }
  if ($env:VCPKG_TARGET_TRIPLET) { return $env:VCPKG_TARGET_TRIPLET }
  return "x64-windows"
}

function Get-CMakeCacheValue {
  param(
    [string]$CachePath,
    [string]$Name
  )

  if (-not (Test-Path $CachePath)) {
    return $null
  }
  $prefix = "${Name}:"
  foreach ($line in Get-Content $CachePath) {
    if ($line.StartsWith($prefix)) {
      $parts = $line.Split("=", 2)
      if ($parts.Length -eq 2) {
        return $parts[1]
      }
    }
  }
  return $null
}

$root = Resolve-RepoRoot
Import-MSVCEnvironment
$cmake = Resolve-CMake
Assert-MinimumCMakeVersion -CMakePath $cmake -MinimumVersion $MinimumCMakeVersion
$ninja = Resolve-Ninja
$cefRoot = Join-Path $root "third_party\\cef"

$vcpkgRoot = $env:VCPKG_ROOT
if (-not $vcpkgRoot) { $vcpkgRoot = $env:VCPKG_INSTALLATION_ROOT }
if (-not $vcpkgRoot) {
  throw "VCPKG_ROOT not set. Set VCPKG_ROOT env var to your vcpkg checkout root."
}

$toolchain = Join-Path $vcpkgRoot "scripts\\buildsystems\\vcpkg.cmake"
if (-not (Test-Path $toolchain)) { throw "vcpkg toolchain not found: $toolchain" }

$absBuild = Join-Path $root $BuildDir
$cachePath = Join-Path $absBuild "CMakeCache.txt"
if (Test-Path $cachePath) {
  $existingGenerator = Get-CMakeCacheValue -CachePath $cachePath -Name "CMAKE_GENERATOR"
  if ($existingGenerator -and ($existingGenerator -notlike "Ninja*")) {
    Write-Warning "Build dir '$absBuild' was configured with '$existingGenerator'. Resetting it to the official Ninja-only path."
    Remove-Item -Recurse -Force -LiteralPath $absBuild
  }
}
New-Item -ItemType Directory -Force -Path $absBuild | Out-Null
$triplet = Resolve-Triplet -Override $Triplet

$cmakeArgs = @(
  "-S", $root,
  "-B", $absBuild,
  "-G", "Ninja",
  "-DCMAKE_MAKE_PROGRAM=$ninja",
  "-DCMAKE_BUILD_TYPE=$Config",
  "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
  "-DVCPKG_TARGET_TRIPLET=$triplet",
  "-DAW_BUILD_CEF_SHELL=$(if ($BuildCefShell) { 'ON' } else { 'OFF' })",
  "-DAW_FETCH_CEF=$(if ($FetchCef) { 'ON' } else { 'OFF' })",
  "-DAW_BUILD_HEADLESS_SHELL=$(if ($SkipHeadlessShell) { 'OFF' } else { 'ON' })"
)

if (Test-Path (Join-Path $cefRoot "include\\cef_version.h")) {
  $cmakeArgs += "-DAW_CEF_ROOT=$cefRoot"
}
elseif ($BuildCefShell) {
  Write-Warning "CEF not found at $cefRoot. Configure will continue, but CEF shell targets will be skipped."
}

& $cmake @cmakeArgs
