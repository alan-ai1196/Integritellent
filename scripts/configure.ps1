param(
  [string]$Preset = "",
  [string]$BuildDir = "out/build-core",
  [ValidateSet("Debug", "Release")]
  [string]$Config = "Debug",
  [string]$Triplet = "",
  [switch]$BuildCefShell,
  [switch]$FetchCef,
  [switch]$SkipHeadlessShell,
  [switch]$NoBootstrap
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

$root = Resolve-RepoRoot
Write-Warning "DEPRECATED: scripts/configure.ps1 is now a Windows bootstrap shim. Use 'bash ./scripts/configure.sh --preset <name>' as the primary entrypoint."

$bash = Get-Command bash -ErrorAction SilentlyContinue
if (-not $bash) {
  throw "bash not found. Install Git Bash (or compatible bash) and retry."
}

$bashArgs = @("./scripts/configure.sh")
if ($Preset) {
  $bashArgs += @("--preset", $Preset)
}
else {
  $bashArgs += @("--build-dir", $BuildDir, "--config", $Config)
  if ($BuildCefShell) { $bashArgs += "--build-cef-shell" }
}
if ($Triplet) { $bashArgs += @("--triplet", $Triplet) }
if ($FetchCef) { $bashArgs += "--fetch-cef" }
if ($SkipHeadlessShell) { $bashArgs += "--skip-headless-shell" }

if ($IsWindows -and -not $NoBootstrap) {
  & (Join-Path $root "scripts/windows_msvc_bootstrap.ps1") -Executable $bash.Source -Arguments $bashArgs -WorkingDirectory $root
}
else {
  Push-Location $root
  try {
    & $bash.Source @bashArgs
    if ($LASTEXITCODE -ne 0) {
      throw "configure.sh failed with exit code $LASTEXITCODE"
    }
  }
  finally {
    Pop-Location
  }
}
