param(
  [string]$BuildDir = "out/build-cef",
  [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
  [string]$Config = "Debug",
  [string]$Url = "https://example.com"
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

$root = Resolve-RepoRoot
$exe = Join-Path $root "$BuildDir\\bin\\$Config\\Integritellent.exe"
if (-not (Test-Path $exe)) {
  throw "Executable not found: $exe (configure with -BuildCefShell and build that shell lane first)"
}

$exeDir = Split-Path -Parent $exe
Push-Location $exeDir
try {
  & $exe --root="$root" --url="$Url"
}
finally {
  Pop-Location
}
