param(
  [string]$BuildDir = "out/build-core",
  [ValidateSet("Debug", "Release")]
  [string]$Config = "Debug"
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
$absBuild = Join-Path $root $BuildDir
if (-not (Test-Path $absBuild)) { throw "Build dir not found: $absBuild (run configure.ps1 or configure.sh first)" }

$cachePath = Join-Path $absBuild "CMakeCache.txt"
$generator = Get-CMakeCacheValue -CachePath $cachePath -Name "CMAKE_GENERATOR"
if ($generator -and ($generator -notlike "Ninja*")) {
  throw "Unsupported generator '$generator'. Official build path is Ninja-only."
}

$configuredType = Get-CMakeCacheValue -CachePath $cachePath -Name "CMAKE_BUILD_TYPE"
if ($configuredType -and $configuredType -ne $Config) {
  throw "Build dir '$BuildDir' was configured for '$configuredType', not '$Config'. Re-run configure with -Config $Config."
}

& $cmake --build $absBuild --parallel
if ($LASTEXITCODE -ne 0) { throw "cmake build failed for $absBuild" }
