param(
    [switch]$InventoryEngineCefLeakPaths,
    [switch]$EnforceEngineCefLeakPaths,
    [switch]$EnforcePathOwnershipRules,
    [switch]$EnforceCoreArchiveIndependence,
    [switch]$EnforceCoreRunnerCrossPlatformPaths,
    [switch]$EnforceCrossPlatformDeleteSemantics,
    [switch]$EnforceBuildGraphConsistency,
    [string]$ReportPath = ""
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
    $here = Split-Path -Parent $PSCommandPath
    return (Resolve-Path (Join-Path $here "..")).Path
}

Write-Warning "DEPRECATED: scripts/check_boundaries.ps1 is a compatibility shim. Use 'bash ./scripts/check_boundaries.sh ...' as the primary entrypoint."

$selectedModes = @()
if ($InventoryEngineCefLeakPaths) { $selectedModes += "--inventory-engine-cef-leak" }
if ($EnforceEngineCefLeakPaths) { $selectedModes += "--enforce-engine-cef-leak" }
if ($EnforcePathOwnershipRules) { $selectedModes += "--enforce-path-ownership" }
if ($EnforceCoreArchiveIndependence) { $selectedModes += "--enforce-core-archive-independence" }
if ($EnforceCoreRunnerCrossPlatformPaths) { $selectedModes += "--enforce-core-runner-cross-platform-paths" }
if ($EnforceCrossPlatformDeleteSemantics) { $selectedModes += "--enforce-cross-platform-delete-semantics" }
if ($EnforceBuildGraphConsistency) { $selectedModes += "--enforce-build-graph-consistency" }

if ($selectedModes.Count -ne 1) {
    throw "Exactly one mode switch must be specified."
}

$bash = Get-Command bash -ErrorAction SilentlyContinue
if (-not $bash) {
    throw "bash not found. Install Git Bash (or compatible bash) and retry."
}

$args = @("./scripts/check_boundaries.sh", $selectedModes[0])
if ($ReportPath) {
    $args += @("--report-path", $ReportPath)
}

$repoRoot = Resolve-RepoRoot
Push-Location $repoRoot
try {
    & $bash.Source @args
    if ($LASTEXITCODE -ne 0) {
        throw "check_boundaries.sh failed with exit code $LASTEXITCODE"
    }
}
finally {
    Pop-Location
}
