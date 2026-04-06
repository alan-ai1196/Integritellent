param(
  [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
  [string]$Config = "Release",
  [string]$Version = "",
  [string]$BuildDir = "out/build-cef",
  [string]$OutDir = "out/packages"
)

$ErrorActionPreference = "Stop"

Write-Warning "Windows packaging helper only: scripts/package.ps1 is for release packaging/smoke and is not the default configure/build workflow."

function Resolve-RepoRoot {
  $here = Split-Path -Parent $PSCommandPath
  return (Resolve-Path (Join-Path $here "..")).Path
}

function Resolve-Pnpm {
  $cmd = Get-Command pnpm -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  throw "pnpm not found. Install pnpm or ensure it is on PATH."
}

function Resolve-Bash {
  $cmd = Get-Command bash -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  throw "bash not found. Install Git Bash (or compatible bash) and ensure it is on PATH."
}

function Invoke-BashScript {
  param(
    [string]$Root,
    [string[]]$Arguments
  )

  $bash = Resolve-Bash
  if ($IsWindows) {
    & (Join-Path $Root "scripts/windows_msvc_bootstrap.ps1") -Executable $bash -Arguments $Arguments -WorkingDirectory $Root
    return
  }

  Push-Location $Root
  try {
    & $bash @Arguments
    if ($LASTEXITCODE -ne 0) {
      throw "Bash command failed with exit code $LASTEXITCODE"
    }
  }
  finally {
    Pop-Location
  }
}

function Read-Version {
  param([string]$Root)
  $versionPath = Join-Path $Root "VERSION"
  if (-not (Test-Path $versionPath)) { throw "VERSION not found at $versionPath" }
  $value = (Get-Content -Path $versionPath -TotalCount 1).Trim()
  if (-not $value) { throw "VERSION is empty" }
  return $value
}

function Get-DefineValue {
  param([string[]]$Lines, [string]$Name)
  foreach ($line in $Lines) {
    $pattern = "^\s*#define\s+" + [regex]::Escape($Name) + "\s+`"([^`"]*)`""
    if ($line -match $pattern) {
      return $Matches[1]
    }
  }
  return ""
}

function Get-LatestSchemaVersion {
  param([string]$Root)
  $migrationsDir = Join-Path $Root "engine/store/migrations"
  if (-not (Test-Path $migrationsDir)) { return 0 }
  $versions = Get-ChildItem -Path $migrationsDir -Filter "*.sql" | ForEach-Object {
    if ($_.BaseName -match "^(\d+)") { [int]$Matches[1] }
  }
  if (-not $versions) { return 0 }
  return ($versions | Measure-Object -Maximum).Maximum
}

function Ensure-UiBuild {
  param([string]$Root)
  $uiDist = Join-Path $Root "apps/ui/dist"
  $index = Join-Path $uiDist "index.html"
  if (Test-Path $index) { return }
  $pnpm = Resolve-Pnpm
  & $pnpm -C (Join-Path $Root "apps/ui") install --frozen-lockfile
  & $pnpm -C (Join-Path $Root "apps/ui") build
}

function Ensure-NativeBuild {
  param([string]$Root, [string]$ConfigName, [string]$BuildDirPath)
  $buildRoot = Join-Path $Root $BuildDirPath
  if (-not (Test-Path $buildRoot)) {
    Invoke-BashScript -Root $Root -Arguments @("./scripts/configure.sh", "--build-dir", $BuildDirPath, "--config", $ConfigName, "--build-cef-shell")
  }
  $binDir = Join-Path $buildRoot "bin/$ConfigName"
  $appExe = Join-Path $binDir "Integritellent.exe"
  $runnerExe = Join-Path $binDir "IntegritellentRunner.exe"
  if ((-not (Test-Path $appExe)) -or (-not (Test-Path $runnerExe))) {
    Invoke-BashScript -Root $Root -Arguments @("./scripts/build.sh", "--build-dir", $BuildDirPath, "--config", $ConfigName)
  }
}

function Resolve-Python {
  $cmd = Get-Command python -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  $cmd = Get-Command py -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  throw "python not found. Install Python 3 or ensure it is on PATH."
}

function Ensure-Templates {
  param([string]$Root)
  $templatesDir = Join-Path $Root "templates"
  $templateZips = @()
  if (Test-Path $templatesDir) {
    $templateZips = Get-ChildItem -Path $templatesDir -Filter "*.integritellent-template.zip" -Recurse -ErrorAction SilentlyContinue
  }
  if ($templateZips -and $templateZips.Count -gt 0) { return }

  $python = Resolve-Python
  & $python (Join-Path $Root "scripts/build_templates.py")

  $templateZips = Get-ChildItem -Path $templatesDir -Filter "*.integritellent-template.zip" -Recurse -ErrorAction SilentlyContinue
  if (-not $templateZips) {
    throw "Template zips missing under $templatesDir after build."
  }
}

function Write-BuildInfo {
  param(
    [string]$Root,
    [string]$BuildDirPath,
    [string]$ConfigName,
    [string]$VersionValue,
    [string]$OutPath
  )
  $generatedHeader = Join-Path $Root (Join-Path $BuildDirPath "generated/src/util/build_info_generated.h")
  $headerLines = @()
  if (Test-Path $generatedHeader) {
    $headerLines = Get-Content -Path $generatedHeader
  }
  $version = Get-DefineValue -Lines $headerLines -Name "INTEGRITELLENT_VERSION_STR"
  if (-not $version) { $version = $VersionValue }
  $commit = Get-DefineValue -Lines $headerLines -Name "INTEGRITELLENT_GIT_SHA_SHORT"
  if (-not $commit) { $commit = "unknown" }
  $buildTs = Get-DefineValue -Lines $headerLines -Name "INTEGRITELLENT_BUILD_TIMESTAMP_UTC"
  if (-not $buildTs) { $buildTs = "unknown" }

  $cefHeader = Join-Path $Root "third_party/cef/include/cef_version.h"
  $cefVersion = ""
  if (Test-Path $cefHeader) {
    $cefLine = Get-Content -Path $cefHeader | Where-Object { $_ -match "^\s*#define\s+CEF_VERSION" } |
    Select-Object -First 1
    $cefPattern = "^\s*#define\s+CEF_VERSION\s+`"([^`"]+)`""
    if ($cefLine -match $cefPattern) {
      $cefVersion = $Matches[1]
    }
  }
  if (-not $cefVersion) { $cefVersion = "unknown" }

  $schemaVersion = Get-LatestSchemaVersion -Root $Root
  $workspaceRoot = "%APPDATA%\\Integritellent\\workspace"
  $workspaceDb = "%APPDATA%\\Integritellent\\workspace\\integritellent.db"
  $logsDir = "%APPDATA%\\Integritellent\\logs"

  $lines = @(
    "app_version: $version",
    "commit: $commit",
    "build_timestamp_utc: $buildTs",
    "build_config: $ConfigName",
    "cef_version: $cefVersion",
    "db_schema_version: $schemaVersion",
    "workspace_root: $workspaceRoot",
    "workspace_db: $workspaceDb",
    "logs_dir: $logsDir"
  )
  $lines | Set-Content -Path $OutPath -Encoding UTF8
}

$root = Resolve-RepoRoot
if (-not $Version) { $Version = Read-Version -Root $root }

$absOut = Join-Path $root $OutDir
New-Item -ItemType Directory -Force -Path $absOut | Out-Null

Ensure-UiBuild -Root $root
Ensure-NativeBuild -Root $root -ConfigName $Config -BuildDirPath $BuildDir
Ensure-Templates -Root $root

$stageName = "Integritellent-v$Version-windows-x64"
$stageRoot = Join-Path $absOut $stageName
if (Test-Path $stageRoot) {
  Remove-Item -Recurse -Force -Path $stageRoot
}
New-Item -ItemType Directory -Force -Path $stageRoot | Out-Null

$buildBin = Join-Path $root (Join-Path $BuildDir "bin/$Config")
$vcpkgBin = Join-Path $root (Join-Path $BuildDir "vcpkg_installed/x64-windows/bin")
$runtimeSearchRoots = @($buildBin, $vcpkgBin)
$uiDist = Join-Path $root "apps/ui/dist"

Copy-Item -Path (Join-Path $buildBin "Integritellent.exe") -Destination (Join-Path $stageRoot "Integritellent.exe") -Force
Copy-Item -Path (Join-Path $buildBin "IntegritellentRunner.exe") -Destination (Join-Path $stageRoot "IntegritellentRunner.exe") -Force

$cefFiles = @(
  "libcef.dll",
  "chrome_elf.dll",
  "icudtl.dat",
  "chrome_100_percent.pak",
  "chrome_200_percent.pak",
  "resources.pak",
  "v8_context_snapshot.bin",
  "libEGL.dll",
  "libGLESv2.dll",
  "d3dcompiler_47.dll",
  "dxcompiler.dll",
  "dxil.dll",
  "vk_swiftshader_icd.json",
  "vk_swiftshader.dll",
  "vulkan-1.dll",
  "archive.dll",
  "bz2.dll",
  "fmt.dll",
  "libcrypto-3-x64.dll",
  "liblzma.dll",
  "libsodium.dll",
  "libssl-3-x64.dll",
  "lz4.dll",
  "spdlog.dll",
  "sqlite3.dll",
  "zlib1.dll",
  "zstd.dll"
)

foreach ($file in $cefFiles) {
  $src = $null
  foreach ($searchRoot in $runtimeSearchRoots) {
    $candidate = Join-Path $searchRoot $file
    if (Test-Path $candidate) {
      $src = $candidate
      break
    }
  }
  if (-not $src) { throw "Required runtime file missing: $file" }
  Copy-Item -Path $src -Destination (Join-Path $stageRoot $file) -Force
}

$localesDir = Join-Path $buildBin "locales"
if (-not (Test-Path $localesDir)) { throw "CEF locales directory missing: $localesDir" }
Copy-Item -Path $localesDir -Destination (Join-Path $stageRoot "locales") -Recurse -Force

if (-not (Test-Path $uiDist)) { throw "UI dist not found: $uiDist" }
Copy-Item -Path $uiDist -Destination (Join-Path $stageRoot "ui") -Recurse -Force

$docsDir = Join-Path $root "docs"
if (Test-Path $docsDir) {
  Copy-Item -Path $docsDir -Destination (Join-Path $stageRoot "docs") -Recurse -Force
}
$templatesDir = Join-Path $root "templates"
if (Test-Path $templatesDir) {
  Copy-Item -Path $templatesDir -Destination (Join-Path $stageRoot "templates") -Recurse -Force
}

Copy-Item -Path (Join-Path $root "LICENSE") -Destination (Join-Path $stageRoot "LICENSE") -Force
if (Test-Path (Join-Path $root "NOTICE")) {
  Copy-Item -Path (Join-Path $root "NOTICE") -Destination (Join-Path $stageRoot "NOTICE") -Force
}
$readmeTxt = Join-Path $root "README.txt"
if (-not (Test-Path $readmeTxt)) { throw "Missing README.txt at repo root." }
Copy-Item -Path $readmeTxt -Destination (Join-Path $stageRoot "README.txt") -Force

$quickstartTxt = Join-Path $root "QUICKSTART.txt"
if (-not (Test-Path $quickstartTxt)) { throw "Missing QUICKSTART.txt at repo root." }
Copy-Item -Path $quickstartTxt -Destination (Join-Path $stageRoot "QUICKSTART.txt") -Force
Copy-Item -Path (Join-Path $root "VERSION") -Destination (Join-Path $stageRoot "VERSION") -Force

$buildInfoPath = Join-Path $stageRoot "build_info.txt"
Write-BuildInfo -Root $root -BuildDirPath $BuildDir -ConfigName $Config -VersionValue $Version -OutPath $buildInfoPath

$requiredBins = @("Integritellent.exe", "IntegritellentRunner.exe")
foreach ($bin in $requiredBins) {
  $path = Join-Path $stageRoot $bin
  if (-not (Test-Path $path)) { throw "Missing required binary: $path" }
}
foreach ($file in $cefFiles) {
  $path = Join-Path $stageRoot $file
  if (-not (Test-Path $path)) { throw "Missing required runtime file: $path" }
}
if (-not (Test-Path (Join-Path $stageRoot "locales"))) {
  throw "Missing locales directory in staging"
}
if (-not (Test-Path (Join-Path $stageRoot "ui/index.html"))) {
  throw "Missing UI dist in staging"
}
$versionPath = Join-Path $stageRoot "VERSION"
if (-not (Test-Path $versionPath)) {
  throw "Missing VERSION in staging"
}
$buildInfoCheck = Join-Path $stageRoot "build_info.txt"
if (-not (Test-Path $buildInfoCheck)) {
  throw "Missing build_info.txt in staging"
}
$templateZipCheck = Get-ChildItem -Path (Join-Path $stageRoot "templates") -Filter "*.integritellent-template.zip" -Recurse -ErrorAction SilentlyContinue
if (-not $templateZipCheck) {
  throw "Missing template zips in staging"
}
$gettingStartedZip = Join-Path $stageRoot "templates\\getting-started\\getting-started.integritellent-template.zip"
if (-not (Test-Path $gettingStartedZip)) {
  throw "Missing getting-started template zip in staging"
}

$zipPath = Join-Path $absOut "integritellent-v$Version-windows-x64-portable.zip"
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path $stageRoot -DestinationPath $zipPath -Force

function Verify-ZipContents {
  param(
    [string]$ZipPath,
    [string]$StageName
  )
  $smokeRoot = Join-Path $env:TEMP ("integritellent_package_smoke_" + [System.Guid]::NewGuid().ToString("N"))
  New-Item -ItemType Directory -Force -Path $smokeRoot | Out-Null
  try {
    Expand-Archive -Path $ZipPath -DestinationPath $smokeRoot -Force
    $smokeStage = Join-Path $smokeRoot $StageName
    if (-not (Test-Path $smokeStage)) {
      throw "Smoke verify: missing root folder in zip: $StageName"
    }
    foreach ($bin in $requiredBins) {
      $path = Join-Path $smokeStage $bin
      if (-not (Test-Path $path)) { throw "Smoke verify: missing binary $bin" }
    }
    foreach ($file in $cefFiles) {
      $path = Join-Path $smokeStage $file
      if (-not (Test-Path $path)) { throw "Smoke verify: missing runtime file $file" }
    }
    if (-not (Test-Path (Join-Path $smokeStage "locales"))) {
      throw "Smoke verify: missing locales directory"
    }
    if (-not (Test-Path (Join-Path $smokeStage "ui\\index.html"))) {
      throw "Smoke verify: missing UI dist"
    }
    if (-not (Test-Path (Join-Path $smokeStage "VERSION"))) {
      throw "Smoke verify: missing VERSION"
    }
    if (-not (Test-Path (Join-Path $smokeStage "build_info.txt"))) {
      throw "Smoke verify: missing build_info.txt"
    }
    $smokeTemplate = Join-Path $smokeStage "templates\\getting-started\\getting-started.integritellent-template.zip"
    if (-not (Test-Path $smokeTemplate)) {
      throw "Smoke verify: missing getting-started template zip"
    }
  }
  finally {
    Remove-Item -Recurse -Force -Path $smokeRoot -ErrorAction SilentlyContinue
  }
}

Verify-ZipContents -ZipPath $zipPath -StageName $stageName
function Normalize-PathString {
  param([string]$PathValue)
  if (-not $PathValue) { return "" }
  try {
    return ([System.IO.Path]::GetFullPath($PathValue)).TrimEnd('\').ToLowerInvariant()
  }
  catch {
    return $PathValue.Trim().TrimEnd('\').ToLowerInvariant()
  }
}

function Invoke-PortableSmoke {
  param(
    [string]$ZipPath,
    [string]$StageName
  )
  $smokeRoot = Join-Path $env:TEMP ("integritellent_portable_smoke_" + [System.Guid]::NewGuid().ToString("N"))
  New-Item -ItemType Directory -Force -Path $smokeRoot | Out-Null
  $oldAppData = $env:APPDATA
  $isolatedBase = Join-Path $smokeRoot "appdata_isolated"
  New-Item -ItemType Directory -Force -Path $isolatedBase | Out-Null
  $env:APPDATA = $isolatedBase
  $expectedAppDataRootRaw = Join-Path $isolatedBase "Integritellent"
  $smokeLog = Join-Path $expectedAppDataRootRaw "logs\\Integritellent.log"
  $repoRootNorm = Normalize-PathString $root
  $repoRootForward = ""
  if ($repoRootNorm) {
    $repoRootForward = $repoRootNorm.Replace("\\", "/")
  }
  try {
    Expand-Archive -Path $ZipPath -DestinationPath $smokeRoot -Force
    $smokeStage = Join-Path $smokeRoot $StageName
    if (-not (Test-Path $smokeStage)) {
      throw "Smoke verify: missing root folder in zip: $StageName"
    }
    $exePath = Join-Path $smokeStage "Integritellent.exe"
    if (-not (Test-Path $exePath)) {
      throw "Smoke verify: missing Integritellent.exe"
    }
    if (Test-Path $smokeLog) {
      Remove-Item -Force $smokeLog -ErrorAction SilentlyContinue
    }
    $proc = Start-Process -FilePath $exePath -WorkingDirectory $smokeStage -PassThru
    Start-Sleep -Seconds 4
    if (-not $proc.HasExited) {
      Stop-Process -Id $proc.Id -Force
    }
    Start-Sleep -Milliseconds 500
    if (-not (Test-Path $smokeLog)) {
      throw "Smoke verify: log not created at $smokeLog"
    }
    $logLines = Get-Content -Path $smokeLog -ErrorAction Stop
    $uiLine = $logLines | Where-Object { $_ -match "UI root:" } | Select-Object -Last 1
    if (-not $uiLine) {
      throw "Smoke verify: UI root line missing in log"
    }
    if ($uiLine -notmatch "UI root: path=(.+) priority=.* portable_ui=(true|false)") {
      throw "Smoke verify: UI root line malformed: $uiLine"
    }
    $uiPath = $Matches[1]
    $portableUi = $Matches[2]
    if ($portableUi -ne "true") {
      throw "Smoke verify: portable_ui not true: $uiLine"
    }
    $expectedUiRoot = Normalize-PathString (Join-Path $smokeStage "ui")
    $actualUiRoot = Normalize-PathString $uiPath
    if ($actualUiRoot -ne $expectedUiRoot) {
      throw "Smoke verify: UI root mismatch. Expected $expectedUiRoot, got $actualUiRoot"
    }
    if ($actualUiRoot -notmatch "\\ui$") {
      throw "Smoke verify: UI root does not end with \\ui: $actualUiRoot"
    }
    $appDataLine = $logLines | Where-Object { $_ -match "AppData root:" } | Select-Object -Last 1
    if (-not $appDataLine) {
      throw "Smoke verify: AppData root line missing in log"
    }
    if ($appDataLine -notmatch "AppData root: (.+)$") {
      throw "Smoke verify: AppData root line malformed: $appDataLine"
    }
    $appDataRoot = Normalize-PathString $Matches[1]
    $expectedAppData = Normalize-PathString $expectedAppDataRootRaw
    if ($appDataRoot -ne $expectedAppData) {
      throw "Smoke verify: AppData root mismatch. Expected $expectedAppData, got $appDataRoot"
    }
    if ($appDataRoot -match "AgenticWorkspace") {
      throw "Smoke verify: legacy appdata root detected: $appDataRoot"
    }

    $actionsLine = $logLines | Where-Object { $_ -match "Actions log path:" } | Select-Object -Last 1
    if (-not $actionsLine) {
      throw "Smoke verify: Actions log path line missing in log"
    }
    if ($actionsLine -notmatch "Actions log path: (.+)$") {
      throw "Smoke verify: Actions log path line malformed: $actionsLine"
    }
    $actionsPathRaw = $Matches[1]
    $actionsPath = Normalize-PathString $actionsPathRaw
    if (-not $actionsPath.StartsWith($appDataRoot)) {
      throw "Smoke verify: Actions log path escaped appdata root. appdata=$appDataRoot actions=$actionsPath"
    }
    if (-not (Test-Path $actionsPathRaw)) {
      throw "Smoke verify: Actions log file missing at $actionsPathRaw"
    }

    $statFailures = @($logLines | Where-Object { $_ -match "failed to stat actions log" })
    if ($statFailures.Count -gt 0) {
      $sample = ($statFailures | Select-Object -First 3) -join " | "
      throw "Smoke verify: found 'failed to stat actions log' in log ($($statFailures.Count) hits). Sample: $sample"
    }

    $tickFailures = @($logLines | Where-Object { $_ -match "LogIndexerService tick failed" })
    if ($tickFailures.Count -gt 0) {
      $sample = ($tickFailures | Select-Object -First 3) -join " | "
      throw "Smoke verify: LogIndexerService tick failed present in log ($($tickFailures.Count) hits). Sample: $sample"
    }

    $logText = ($logLines -join "`n").ToLowerInvariant()
    if ($repoRootNorm -and $logText.Contains($repoRootNorm)) {
      throw "Smoke verify: repo path leaked in log ($repoRootNorm)"
    }
    if ($repoRootForward -and $logText.Contains($repoRootForward)) {
      throw "Smoke verify: repo path leaked in log ($repoRootForward)"
    }

    $runnerExe = Join-Path $smokeStage "IntegritellentRunner.exe"
    if (-not (Test-Path $runnerExe)) {
      throw "Smoke verify: missing IntegritellentRunner.exe"
    }
    $qrRoot = Join-Path $smokeRoot "quick_resume_selfcheck"
    New-Item -ItemType Directory -Force -Path $qrRoot | Out-Null
    $qrStdout = Join-Path $qrRoot "quick_resume_selfcheck_stdout.txt"
    & $runnerExe --quick-resume-selfcheck --out-dir="$qrRoot" 2>&1 |
      Tee-Object -FilePath $qrStdout
    if ($LASTEXITCODE -ne 0) {
      throw "Smoke verify: quick-resume selfcheck failed"
    }
    $qrReport = Join-Path $qrRoot "quick_resume_selfcheck.txt"
    if (-not (Test-Path $qrReport)) {
      throw "Smoke verify: quick-resume report missing at $qrReport"
    }
    $qrLines = Get-Content -Path $qrReport -ErrorAction Stop
    $mhtmlLine = $qrLines | Where-Object { $_ -like "offline_mhtml=*" } | Select-Object -First 1
    $pngLine = $qrLines | Where-Object { $_ -like "offline_png=*" } | Select-Object -First 1
    if (-not $mhtmlLine -or -not $pngLine) {
      throw "Smoke verify: quick-resume report missing offline artifact paths"
    }
    $mhtmlRaw = $mhtmlLine.Substring("offline_mhtml=".Length)
    $pngRaw = $pngLine.Substring("offline_png=".Length)
    $mhtmlNorm = Normalize-PathString $mhtmlRaw
    $pngNorm = Normalize-PathString $pngRaw
    if ($mhtmlNorm -and $repoRootNorm -and $mhtmlNorm.Contains($repoRootNorm)) {
      throw "Smoke verify: offline mhtml leaked into repo path: $mhtmlRaw"
    }
    if ($pngNorm -and $repoRootNorm -and $pngNorm.Contains($repoRootNorm)) {
      throw "Smoke verify: offline png leaked into repo path: $pngRaw"
    }
    if ($mhtmlNorm -notmatch "\\integritellent\\workspaces\\") {
      throw "Smoke verify: offline mhtml not under AppData workspaces: $mhtmlRaw"
    }
    if ($pngNorm -notmatch "\\integritellent\\workspaces\\") {
      throw "Smoke verify: offline png not under AppData workspaces: $pngRaw"
    }
    $mhtmlExistsLine = $qrLines | Where-Object { $_ -like "mhtml_exists=*" } | Select-Object -First 1
    $pngExistsLine = $qrLines | Where-Object { $_ -like "png_exists=*" } | Select-Object -First 1
    if ($mhtmlExistsLine -and $mhtmlExistsLine -notmatch "true") {
      throw "Smoke verify: offline mhtml missing according to report"
    }
    if ($pngExistsLine -and $pngExistsLine -notmatch "true") {
      throw "Smoke verify: offline png missing according to report"
    }
    $runnerLogPath = ""
    if ($mhtmlRaw -match "(?i)^(.+\\\\Integritellent)\\\\workspaces\\\\") {
      $runnerLogPath = Join-Path $Matches[1] "logs\\IntegritellentRunner.log"
    }
    if ($runnerLogPath -and (Test-Path $runnerLogPath)) {
      $runnerLogText = (Get-Content -Path $runnerLogPath -ErrorAction Stop) -join "`n"
      $runnerLogText = $runnerLogText.ToLowerInvariant()
      if ($repoRootNorm -and $runnerLogText.Contains($repoRootNorm)) {
        throw "Smoke verify: repo path leaked in runner log ($runnerLogPath)"
      }
      if ($repoRootForward -and $runnerLogText.Contains($repoRootForward)) {
        throw "Smoke verify: repo path leaked in runner log ($runnerLogPath)"
      }
    }

    $unicodeSuffix = "unicode_" + [char]0x6D4B + [char]0x8BD5
    $unicodeRoot = Join-Path $smokeRoot $unicodeSuffix
    New-Item -ItemType Directory -Force -Path $unicodeRoot | Out-Null
    Expand-Archive -Path $ZipPath -DestinationPath $unicodeRoot -Force
    $unicodeStage = Join-Path $unicodeRoot $StageName
    if (-not (Test-Path $unicodeStage)) {
      throw "Smoke verify: missing unicode root folder in zip: $StageName"
    }
    $unicodeExe = Join-Path $unicodeStage "Integritellent.exe"
    if (-not (Test-Path $unicodeExe)) {
      throw "Smoke verify: missing unicode Integritellent.exe"
    }
    $unicodeProc = Start-Process -FilePath $unicodeExe -WorkingDirectory $unicodeStage -PassThru
    Start-Sleep -Seconds 4
    if (-not $unicodeProc.HasExited) {
      Stop-Process -Id $unicodeProc.Id -Force
    }
    Start-Sleep -Milliseconds 500
    $unicodeLogLines = Get-Content -Path $smokeLog -ErrorAction Stop
    $unicodeUiLine = $unicodeLogLines | Where-Object { $_ -match "UI root:" } | Select-Object -Last 1
    if (-not $unicodeUiLine) {
      throw "Smoke verify: unicode UI root line missing in log"
    }
    if ($unicodeUiLine -notmatch "UI root: path=(.+) priority=.* portable_ui=(true|false)") {
      throw "Smoke verify: unicode UI root line malformed: $unicodeUiLine"
    }
    $unicodeUiPath = Normalize-PathString $Matches[1]
    $expectedUnicodeUiRoot = Normalize-PathString (Join-Path $unicodeStage "ui")
    if ($unicodeUiPath -ne $expectedUnicodeUiRoot) {
      throw "Smoke verify: unicode UI root mismatch. Expected $expectedUnicodeUiRoot, got $unicodeUiPath"
    }
  }
  finally {
    $env:APPDATA = $oldAppData
    Remove-Item -Recurse -Force -Path $smokeRoot -ErrorAction SilentlyContinue
  }
}

Invoke-PortableSmoke -ZipPath $zipPath -StageName $stageName
Write-Host "Package created: $zipPath"
