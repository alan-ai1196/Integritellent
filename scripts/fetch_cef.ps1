param(
    [string]$CefVersion = '',
    [ValidateSet('standard', 'minimal', 'client')]
    [string]$Dist = 'standard',
    [string]$Platform = '',
    [string]$BaseUrl = '',
    [string]$ExpectedSha256 = '',
    [string]$ExpectedSha1 = '',
    [switch]$Force
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
$python = Resolve-ToolCommand -Names @('python3', 'python', 'py')
$arguments = @((Join-Path $repoRoot 'scripts/fetch_cef.py'))

if ($CefVersion) {
    $arguments += @('--version', $CefVersion)
}
if ($Dist) {
    $arguments += @('--dist', $Dist)
}
if ($Platform) {
    $arguments += @('--platform', $Platform)
}
if ($BaseUrl) {
    $arguments += @('--base-url', $BaseUrl)
}
if ($ExpectedSha256) {
    $arguments += @('--expected-sha256', $ExpectedSha256)
}
if ($ExpectedSha1) {
    $arguments += @('--expected-sha1', $ExpectedSha1)
}
if ($Force) {
    $arguments += '--force'
}

Invoke-RepoCommand -RepoRoot $repoRoot -Executable $python -Arguments $arguments
