param(
    [string]$RunnerBin = "",
    [string]$OutRoot = "out/core-selfchecks"
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
    $here = Split-Path -Parent $PSCommandPath
    return (Resolve-Path (Join-Path $here "..")).Path
}

Write-Warning "DEPRECATED: scripts/run_core_selfchecks.ps1 is a compatibility shim. Use 'bash ./scripts/run_core_selfchecks.sh ...' as the primary entrypoint."

$bash = Get-Command bash -ErrorAction SilentlyContinue
if (-not $bash) {
    throw "bash not found. Install Git Bash (or compatible bash) and retry."
}

$args = @("./scripts/run_core_selfchecks.sh")
if ($RunnerBin) {
    $args += @("--runner-bin", $RunnerBin)
}
if ($OutRoot) {
    $args += @("--out-root", $OutRoot)
}

$repoRoot = Resolve-RepoRoot
Push-Location $repoRoot
try {
    & $bash.Source @args
    if ($LASTEXITCODE -ne 0) {
        throw "run_core_selfchecks.sh failed with exit code $LASTEXITCODE"
    }
}
finally {
    Pop-Location
}
