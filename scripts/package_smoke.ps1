param(
    [Parameter(Mandatory)]
    [string]$ZipPath,
    [string]$WorkRoot = 'out/package-smoke'
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
$resolvedZipPath = Resolve-RepoPath -RepoRoot $repoRoot -Path $ZipPath
if (-not (Test-Path -LiteralPath $resolvedZipPath)) {
    throw "Portable package not found: $resolvedZipPath"
}

$resolvedWorkRoot = Resolve-RepoPath -RepoRoot $repoRoot -Path $WorkRoot
if (Test-Path -LiteralPath $resolvedWorkRoot) {
    Remove-Item -LiteralPath $resolvedWorkRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $resolvedWorkRoot | Out-Null

function Normalize-PathString {
    param([string]$PathValue)

    if ([string]::IsNullOrWhiteSpace($PathValue)) {
        return ''
    }

    try {
        return ([System.IO.Path]::GetFullPath($PathValue)).TrimEnd('\').ToLowerInvariant()
    }
    catch {
        return $PathValue.Trim().TrimEnd('\').ToLowerInvariant()
    }
}

function Get-PackageStageRoot {
    param([string]$ExpandedRoot)

    $directories = Get-ChildItem -LiteralPath $ExpandedRoot -Directory -ErrorAction Stop
    if ($directories.Count -ne 1) {
        throw "Expected exactly one top-level directory in portable package, found $($directories.Count)."
    }

    return $directories[0].FullName
}

function Assert-PackageContents {
    param([string]$StageRoot)

    $requiredFiles = @(
        'Integritellent.exe',
        'IntegritellentRunner.exe',
        'libcef.dll',
        'chrome_elf.dll',
        'icudtl.dat',
        'chrome_100_percent.pak',
        'chrome_200_percent.pak',
        'resources.pak',
        'v8_context_snapshot.bin',
        'libEGL.dll',
        'libGLESv2.dll',
        'd3dcompiler_47.dll',
        'dxcompiler.dll',
        'dxil.dll',
        'vk_swiftshader_icd.json',
        'vk_swiftshader.dll',
        'vulkan-1.dll',
        'archive.dll',
        'bz2.dll',
        'fmt.dll',
        'libcrypto-3-x64.dll',
        'liblzma.dll',
        'libsodium.dll',
        'libssl-3-x64.dll',
        'lz4.dll',
        'spdlog.dll',
        'sqlite3.dll',
        'zlib1.dll',
        'zstd.dll',
        'LICENSE',
        'README.md',
        'docs/DEVELOPMENT.md',
        'VERSION',
        'build_info.txt'
    )

    foreach ($fileName in $requiredFiles) {
        $candidate = Join-Path $StageRoot $fileName
        if (-not (Test-Path -LiteralPath $candidate)) {
            throw "Portable package is missing required file: $candidate"
        }
    }

    foreach ($directoryName in @('docs', 'templates', 'ui', 'locales')) {
        $candidate = Join-Path $StageRoot $directoryName
        if (-not (Test-Path -LiteralPath $candidate)) {
            throw "Portable package is missing required directory: $candidate"
        }
    }

    $uiIndex = Join-Path $StageRoot 'ui/index.html'
    if (-not (Test-Path -LiteralPath $uiIndex)) {
        throw "Portable package is missing UI index: $uiIndex"
    }

    $templateZip = Join-Path $StageRoot 'templates/getting-started/getting-started.integritellent-template.zip'
    if (-not (Test-Path -LiteralPath $templateZip)) {
        throw "Portable package is missing required template archive: $templateZip"
    }
}

function Invoke-PortableSmoke {
    param(
        [string]$StageRoot,
        [string]$SmokeRoot
    )

    $oldAppData = $env:APPDATA
    $isolatedBase = Join-Path $SmokeRoot 'appdata_isolated'
    $packageRunRoot = Join-Path $SmokeRoot 'runtime'
    New-Item -ItemType Directory -Force -Path $isolatedBase | Out-Null
    New-Item -ItemType Directory -Force -Path $packageRunRoot | Out-Null

    $env:APPDATA = $isolatedBase
    $expectedAppDataRootRaw = Join-Path $isolatedBase 'Integritellent'
    $smokeLog = Join-Path $expectedAppDataRootRaw 'logs/Integritellent.log'
    $repoRootNorm = Normalize-PathString $repoRoot
    $repoRootForward = $repoRootNorm.Replace('\', '/')

    try {
        $exePath = Join-Path $StageRoot 'Integritellent.exe'
        $proc = Start-Process -FilePath $exePath -WorkingDirectory $StageRoot -PassThru
        Start-Sleep -Seconds 4
        if (-not $proc.HasExited) {
            Stop-Process -Id $proc.Id -Force
        }
        Start-Sleep -Milliseconds 500

        if (-not (Test-Path -LiteralPath $smokeLog)) {
            throw "Smoke verify: log not created at $smokeLog"
        }

        $logLines = Get-Content -Path $smokeLog -ErrorAction Stop
        $uiLine = $logLines | Where-Object { $_ -match 'UI root:' } | Select-Object -Last 1
        if (-not $uiLine -or $uiLine -notmatch 'UI root: path=(.+) priority=.* portable_ui=(true|false)') {
            throw "Smoke verify: malformed UI root line: $uiLine"
        }
        $actualUiRoot = Normalize-PathString $Matches[1]
        $expectedUiRoot = Normalize-PathString (Join-Path $StageRoot 'ui')
        if ($Matches[2] -ne 'true' -or $actualUiRoot -ne $expectedUiRoot) {
            throw "Smoke verify: portable UI root mismatch. Expected $expectedUiRoot, got $actualUiRoot"
        }

        $appDataLine = $logLines | Where-Object { $_ -match 'AppData root:' } | Select-Object -Last 1
        if (-not $appDataLine -or $appDataLine -notmatch 'AppData root: (.+)$') {
            throw "Smoke verify: malformed AppData root line: $appDataLine"
        }
        $appDataRoot = Normalize-PathString $Matches[1]
        $expectedAppData = Normalize-PathString $expectedAppDataRootRaw
        if ($appDataRoot -ne $expectedAppData) {
            throw "Smoke verify: AppData root mismatch. Expected $expectedAppData, got $appDataRoot"
        }

        $actionsLine = $logLines | Where-Object { $_ -match 'Actions log path:' } | Select-Object -Last 1
        if (-not $actionsLine -or $actionsLine -notmatch 'Actions log path: (.+)$') {
            throw "Smoke verify: malformed Actions log path line: $actionsLine"
        }
        $actionsPathRaw = $Matches[1]
        $actionsPath = Normalize-PathString $actionsPathRaw
        if (-not $actionsPath.StartsWith($appDataRoot)) {
            throw "Smoke verify: Actions log path escaped AppData root. appdata=$appDataRoot actions=$actionsPath"
        }
        if (-not (Test-Path -LiteralPath $actionsPathRaw)) {
            throw "Smoke verify: actions log missing at $actionsPathRaw"
        }

        $logText = ($logLines -join "`n").ToLowerInvariant()
        if (($repoRootNorm -and $logText.Contains($repoRootNorm)) -or ($repoRootForward -and $logText.Contains($repoRootForward))) {
            throw 'Smoke verify: repository path leaked into runtime log.'
        }

        $runnerExe = Join-Path $StageRoot 'IntegritellentRunner.exe'
        $quickResumeRoot = Join-Path $packageRunRoot 'quick_resume_selfcheck'
        New-Item -ItemType Directory -Force -Path $quickResumeRoot | Out-Null
        $quickResumeStdout = Join-Path $quickResumeRoot 'quick_resume_selfcheck_stdout.txt'
        & $runnerExe --quick-resume-selfcheck --out-dir="$quickResumeRoot" 2>&1 |
            Tee-Object -FilePath $quickResumeStdout | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw 'Smoke verify: quick-resume selfcheck failed'
        }

        $quickResumeReport = Join-Path $quickResumeRoot 'quick_resume_selfcheck.txt'
        if (-not (Test-Path -LiteralPath $quickResumeReport)) {
            throw "Smoke verify: quick-resume report missing at $quickResumeReport"
        }

        $qrLines = Get-Content -Path $quickResumeReport -ErrorAction Stop
        $mhtmlLine = $qrLines | Where-Object { $_ -like 'offline_mhtml=*' } | Select-Object -First 1
        $pngLine = $qrLines | Where-Object { $_ -like 'offline_png=*' } | Select-Object -First 1
        if (-not $mhtmlLine -or -not $pngLine) {
            throw 'Smoke verify: quick-resume report missing offline artifact paths'
        }

        $mhtmlNorm = Normalize-PathString $mhtmlLine.Substring('offline_mhtml='.Length)
        $pngNorm = Normalize-PathString $pngLine.Substring('offline_png='.Length)
        if (($mhtmlNorm -and $repoRootNorm -and $mhtmlNorm.Contains($repoRootNorm)) -or ($pngNorm -and $repoRootNorm -and $pngNorm.Contains($repoRootNorm))) {
            throw 'Smoke verify: quick-resume artifacts leaked into repository path'
        }
        if ($mhtmlNorm -notmatch '\\integritellent\\workspaces\\' -or $pngNorm -notmatch '\\integritellent\\workspaces\\') {
            throw 'Smoke verify: quick-resume artifacts are not rooted under AppData workspaces'
        }

        $unicodeRoot = Join-Path $SmokeRoot ('unicode_' + [char]0x6D4B + [char]0x8BD5)
        New-Item -ItemType Directory -Force -Path $unicodeRoot | Out-Null
        Copy-Item -LiteralPath $StageRoot -Destination $unicodeRoot -Recurse -Force
        $unicodeStage = Join-Path $unicodeRoot (Split-Path -Leaf $StageRoot)
        $unicodeExe = Join-Path $unicodeStage 'Integritellent.exe'
        $unicodeProc = Start-Process -FilePath $unicodeExe -WorkingDirectory $unicodeStage -PassThru
        Start-Sleep -Seconds 4
        if (-not $unicodeProc.HasExited) {
            Stop-Process -Id $unicodeProc.Id -Force
        }
        Start-Sleep -Milliseconds 500

        $unicodeLogLines = Get-Content -Path $smokeLog -ErrorAction Stop
        $unicodeUiLine = $unicodeLogLines | Where-Object { $_ -match 'UI root:' } | Select-Object -Last 1
        if (-not $unicodeUiLine -or $unicodeUiLine -notmatch 'UI root: path=(.+) priority=.* portable_ui=(true|false)') {
            throw "Smoke verify: malformed unicode UI root line: $unicodeUiLine"
        }
        $unicodeUiRoot = Normalize-PathString $Matches[1]
        $expectedUnicodeUiRoot = Normalize-PathString (Join-Path $unicodeStage 'ui')
        if ($unicodeUiRoot -ne $expectedUnicodeUiRoot) {
            throw "Smoke verify: unicode UI root mismatch. Expected $expectedUnicodeUiRoot, got $unicodeUiRoot"
        }
    }
    finally {
        $env:APPDATA = $oldAppData
    }

    Write-Host "Portable smoke log: $smokeLog"
}

$extractRoot = Join-Path $resolvedWorkRoot 'expanded'
Expand-Archive -Path $resolvedZipPath -DestinationPath $extractRoot -Force
$stageRoot = Get-PackageStageRoot -ExpandedRoot $extractRoot
Assert-PackageContents -StageRoot $stageRoot
Invoke-PortableSmoke -StageRoot $stageRoot -SmokeRoot $resolvedWorkRoot
Write-Host "Portable package smoke passed: $resolvedZipPath"
