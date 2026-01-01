param(
  [string]$BuildDir = "out/build",
  [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
  [string]$Config = "Debug",
  [string]$Url = "http://localhost:5174/?v=v1"
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

$root = Resolve-RepoRoot
$exe = Join-Path $root "$BuildDir\\bin\\$Config\\AgenticWorkspace.exe"
if (-not (Test-Path $exe)) { throw "Executable not found: $exe (run build.ps1 first)" }

$exeDir = Split-Path -Parent $exe
Push-Location $exeDir
try {
  & $exe --root="$root" --url="$Url"
}
finally {
  Pop-Location
}
