param(
    [string]$Preset = 'ninja-selfcheck-release',
    [string]$Configuration = '',
    [switch]$Verbose,
    [switch]$CI
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
if ($CI) {
    $env:CI = 'true'
}

$arguments = @('--preset', $Preset)
if ($Configuration) {
    $arguments += @('--build-config', $Configuration)
}
if ($Verbose) {
    $arguments += '--verbose'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable 'ctest' -Arguments $arguments
