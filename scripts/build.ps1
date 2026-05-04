param(
    [string]$Preset = 'ninja-build-release',
    [string]$Configuration = '',
    [switch]$Clean,
    [switch]$Verbose,
    [switch]$CI
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
if ($CI) {
    $env:CI = 'true'
}

$arguments = @('--build', '--preset', $Preset)
if ($Configuration) {
    $arguments += @('--config', $Configuration)
}
if ($Clean) {
    $arguments += '--clean-first'
}
if ($Verbose) {
    $arguments += '--verbose'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable 'cmake' -Arguments $arguments -BootstrapMsvc
