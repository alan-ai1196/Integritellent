param(
  [string]$BuildDir = "out/build",
  [ValidateSet("Debug","Release","RelWithDebInfo","MinSizeRel")]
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

$root = Resolve-RepoRoot
$cmake = Resolve-CMake
$absBuild = Join-Path $root $BuildDir
if (-not (Test-Path $absBuild)) { throw "Build dir not found: $absBuild (run configure.ps1 first)" }

& $cmake --build $absBuild --config $Config --target AgenticWorkspace
& $cmake --build $absBuild --config $Config --target AgenticWorkspaceRunner
