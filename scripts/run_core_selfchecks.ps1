param(
  [string]$RunnerBin = "",
  [string]$OutRoot = "out/core-selfchecks"
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

function Resolve-RunnerPath {
  param(
    [string]$RepoRoot,
    [string]$RequestedRunner
  )

  if ($RequestedRunner) {
    $candidate = $RequestedRunner
    if (-not [System.IO.Path]::IsPathRooted($candidate)) {
      $candidate = Join-Path $RepoRoot $candidate
    }
    if (-not (Test-Path $candidate)) {
      throw "Runner binary not found: $candidate"
    }
    return (Resolve-Path $candidate).Path
  }

  $candidates = @(
    "out/ninja-debug/bin/Debug/IntegritellentRunnerCore.exe",
    "out/build-core/bin/Debug/IntegritellentRunnerCore.exe",
    "out/build-core/bin/Release/IntegritellentRunnerCore.exe",
    "out/build-core/bin/Debug/IntegritellentRunnerCore",
    "out/build-core/bin/Release/IntegritellentRunnerCore"
  )

  foreach ($rel in $candidates) {
    $path = Join-Path $RepoRoot $rel
    if (Test-Path $path) {
      return (Resolve-Path $path).Path
    }
  }

  throw "No IntegritellentRunnerCore binary found in known output paths."
}

$checks = @(
  @{ Flag = "--headless-shell-selfcheck"; Dir = "headless" },
  @{ Flag = "--plugin-selfcheck"; Dir = "plugin" },
  @{ Flag = "--capability-registry-selfcheck"; Dir = "capability" },
  @{ Flag = "--policy-decision-selfcheck"; Dir = "policy" },
  @{ Flag = "--storage-gc-selfcheck"; Dir = "storage_gc" },
  @{ Flag = "--env-isolation-selfcheck"; Dir = "env_isolation" },
  @{ Flag = "--world-state-selfcheck"; Dir = "world_state" },
  @{ Flag = "--world-events-selfcheck"; Dir = "world_events" },
  @{ Flag = "--contract-semantics-selfcheck"; Dir = "contract_semantics" }
)

$repoRoot = Resolve-RepoRoot
$runner = Resolve-RunnerPath -RepoRoot $repoRoot -RequestedRunner $RunnerBin

$outPath = $OutRoot
if (-not [System.IO.Path]::IsPathRooted($outPath)) {
  $outPath = Join-Path $repoRoot $outPath
}
New-Item -ItemType Directory -Force -Path $outPath | Out-Null

Write-Host "Using core runner: $runner"
Write-Host "Writing selfcheck outputs to: $outPath"

foreach ($check in $checks) {
  $targetDir = Join-Path $outPath $check.Dir
  New-Item -ItemType Directory -Force -Path $targetDir | Out-Null

  Write-Host "Running $($check.Flag)..."
  & $runner $check.Flag "--out-dir=$targetDir"
  if ($LASTEXITCODE -ne 0) {
    throw "Selfcheck failed: $($check.Flag)"
  }
}

Write-Host "Core selfcheck suite completed successfully."