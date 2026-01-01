param(
  [string]$CefVersion = "138.0.54+gf75f6a3+chromium-138.0.7204.298",
  [ValidateSet("standard","minimal","client")]
  [string]$Dist = "standard",
  [string]$Platform = "windows64",
  [string]$BaseUrl = "https://cef-builds.spotifycdn.com",
  # SHA1 from https://cef-builds.spotifycdn.com/index.json (stable windows64 standard at the time of writing).
  [string]$ExpectedSha1 = "52cd1a3264a1649d2526fa0ceb06f73e2b632870",
  [switch]$Force
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

$root = Resolve-RepoRoot
$cefDir = Join-Path $root "third_party\\cef"

if (-not $Force -and (Test-Path (Join-Path $cefDir "include\\cef_version.h"))) {
  Write-Host "CEF already present: $cefDir"
  exit 0
}

$downloadsDir = Join-Path $root "third_party\\_downloads"
New-Item -ItemType Directory -Force -Path $downloadsDir | Out-Null

$suffix = ""
if ($Dist -eq "minimal") { $suffix = "_minimal" }
if ($Dist -eq "client") { $suffix = "_client" }

$archiveName = "cef_binary_${CefVersion}_${Platform}${suffix}.tar.bz2"
$archiveUrl = "$BaseUrl/$archiveName"
$archivePath = Join-Path $downloadsDir $archiveName

Write-Host "Downloading: $archiveUrl"
Invoke-WebRequest -UseBasicParsing -Uri $archiveUrl -OutFile $archivePath

if ($ExpectedSha1 -and $ExpectedSha1.Trim().Length -gt 0) {
  $actual = (Get-FileHash -Algorithm SHA1 -Path $archivePath).Hash.ToLowerInvariant()
  $expected = $ExpectedSha1.ToLowerInvariant()
  if ($actual -ne $expected) {
    throw "SHA1 mismatch for $archiveName. expected=$expected actual=$actual"
  }
  Write-Host "SHA1 OK: $actual"
} else {
  Write-Warning "ExpectedSha1 not provided; skipping hash verification."
}

$extractRoot = Join-Path $root "third_party\\_cef_extract"
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $extractRoot
New-Item -ItemType Directory -Force -Path $extractRoot | Out-Null

Write-Host "Extracting to: $extractRoot"
tar -xf $archivePath -C $extractRoot

$extractedDir = Get-ChildItem -Path $extractRoot -Directory | Select-Object -First 1
if (-not $extractedDir) { throw "Extraction failed: no directory found in $extractRoot" }

Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $cefDir
Move-Item -Path $extractedDir.FullName -Destination $cefDir

if (-not (Test-Path (Join-Path $cefDir "include\\cef_version.h"))) {
  throw "CEF structure check failed: include\\cef_version.h missing in $cefDir"
}
if (-not (Test-Path (Join-Path $cefDir "Release\\libcef.dll"))) {
  throw "CEF structure check failed: Release\\libcef.dll missing in $cefDir"
}
if (-not (Test-Path (Join-Path $cefDir "cmake\\cef_variables.cmake"))) {
  throw "CEF structure check failed: cmake\\cef_variables.cmake missing in $cefDir"
}

Write-Host "CEF ready: $cefDir"
