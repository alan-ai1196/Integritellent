param(
    [string]$CefVersion = "",
    [ValidateSet("standard", "minimal", "client")]
    [string]$Dist = "standard",
    [string]$Platform = "",
    [string]$BaseUrl = "",
    [string]$ExpectedSha1 = "",
    [switch]$Force
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
    $here = Split-Path -Parent $PSCommandPath
    return (Resolve-Path (Join-Path $here "..")).Path
}

function Resolve-Python {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if ($python) { return $python.Source }

    $py = Get-Command py -ErrorAction SilentlyContinue
    if ($py) { return $py.Source }

    throw "python not found. Install Python 3 and retry."
}

Write-Warning "DEPRECATED: scripts/fetch_cef.ps1 is a compatibility shim. Use 'bash ./scripts/fetch_cef.sh' as the primary entrypoint."

$root = Resolve-RepoRoot
$python = Resolve-Python
$args = @((Join-Path $root "scripts/fetch_cef.py"))

if ($CefVersion) { $args += @("--version", $CefVersion) }
if ($Dist) { $args += @("--dist", $Dist) }
if ($Platform) { $args += @("--platform", $Platform) }
if ($BaseUrl) { $args += @("--base-url", $BaseUrl) }
if ($ExpectedSha1) { $args += @("--expected-sha1", $ExpectedSha1) }
if ($Force) { $args += "--force" }

& $python @args
if ($LASTEXITCODE -ne 0) {
    throw "fetch_cef.py failed with exit code $LASTEXITCODE"
}
