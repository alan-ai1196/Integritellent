param(
    [string]$Preset = 'ninja-release',
    [switch]$Fresh,
    [switch]$Verbose,
    [switch]$CI
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
if ($CI) {
    $env:CI = 'true'
}

$arguments = @('--preset', $Preset)
if ($Fresh) {
    $arguments = @('--fresh') + $arguments
}
if ($Verbose) {
    $arguments += '--log-level=VERBOSE'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable 'cmake' -Arguments $arguments -BootstrapMsvc
