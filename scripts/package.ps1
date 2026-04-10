param(
    [string]$Preset = 'ninja-package-release-cef',
    [switch]$Verbose,
    [switch]$CI
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
if ($CI) {
    $env:CI = 'true'
}

$arguments = @('--preset', $Preset)
if ($Verbose) {
    $arguments += '--verbose'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable 'cpack' -Arguments $arguments
