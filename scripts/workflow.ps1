param(
    [string]$Preset = 'ninja-workflow-release',
    [switch]$Fresh,
    [switch]$Verbose,
    [switch]$CI
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
if ($CI) {
    $env:CI = 'true'
}

$arguments = @('--workflow', '--preset', $Preset)
if ($Fresh) {
    $arguments += '--fresh'
}
if ($Verbose) {
    $arguments += '--verbose'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable 'cmake' -Arguments $arguments -BootstrapMsvc
