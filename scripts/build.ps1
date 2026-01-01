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

$root = Resolve-RepoRoot
$absBuild = Join-Path $root $BuildDir
if (-not (Test-Path $absBuild)) { throw "Build dir not found: $absBuild (run configure.ps1 first)" }

cmake --build $absBuild --config $Config --target AgenticWorkspace
