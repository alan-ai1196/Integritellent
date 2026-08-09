param(
    [switch]$InventoryEngineCefLeakPaths,
    [switch]$EnforceEngineCefLeakPaths,
    [switch]$EnforcePathOwnershipRules,
    [switch]$EnforceCoreArchiveIndependence,
    [switch]$EnforceCoreRunnerCrossPlatformPaths,
    [switch]$EnforceCrossPlatformDeleteSemantics,
    [switch]$EnforceBuildGraphConsistency,
    [string]$ReportPath = ''
)

. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-RepoRoot -ScriptDirectory $PSScriptRoot
Set-Location $repoRoot

$selectedModes = @()
if ($InventoryEngineCefLeakPaths) { $selectedModes += 'inventory_engine_cef_leak' }
if ($EnforceEngineCefLeakPaths) { $selectedModes += 'enforce_engine_cef_leak' }
if ($EnforcePathOwnershipRules) { $selectedModes += 'enforce_path_ownership' }
if ($EnforceCoreArchiveIndependence) { $selectedModes += 'enforce_core_archive_independence' }
if ($EnforceCoreRunnerCrossPlatformPaths) { $selectedModes += 'enforce_core_runner_cross_platform_paths' }
if ($EnforceCrossPlatformDeleteSemantics) { $selectedModes += 'enforce_cross_platform_delete_semantics' }
if ($EnforceBuildGraphConsistency) { $selectedModes += 'enforce_build_graph_consistency' }

if ($selectedModes.Count -ne 1) {
    throw 'Exactly one mode switch must be specified.'
}

function Resolve-ReportPath {
    param([string]$PathValue)

    if ([string]::IsNullOrWhiteSpace($PathValue)) {
        return ''
    }

    return Resolve-RepoPath -RepoRoot $repoRoot -Path $PathValue
}

function Write-Report {
    param(
        [Parameter(Mandatory)]
        [string]$Payload,
        [string]$PathValue = ''
    )

    if ([string]::IsNullOrWhiteSpace($PathValue)) {
        Write-Host $Payload
        return
    }

    $resolvedPath = Resolve-ReportPath -PathValue $PathValue
    $reportDir = Split-Path -Parent $resolvedPath
    if ($reportDir) {
        New-Item -ItemType Directory -Force -Path $reportDir | Out-Null
    }
    Set-Content -Path $resolvedPath -Value $Payload -Encoding utf8
    Write-Host "Inventory report written to $resolvedPath"
}

function Get-SearchTargetPaths {
    param(
        [Parameter(Mandatory)]
        [string[]]$Paths
    )

    $resolvedTargets = New-Object System.Collections.Generic.List[string]
    foreach ($pathValue in $Paths) {
        $resolvedPath = Resolve-RepoPath -RepoRoot $repoRoot -Path $pathValue
        if (-not (Test-Path -LiteralPath $resolvedPath)) {
            continue
        }

        if (Test-Path -LiteralPath $resolvedPath -PathType Leaf) {
            $resolvedTargets.Add($resolvedPath)
            continue
        }

        Get-ChildItem -LiteralPath $resolvedPath -File -Recurse -ErrorAction Stop |
        Where-Object {
            $_.FullName -notmatch '[\\/](node_modules|out|\.git)([\\/]|$)'
        } |
        ForEach-Object {
            $resolvedTargets.Add($_.FullName)
        }
    }

    return [string[]]$resolvedTargets
}

function Get-CollectMatchesResult {
    param(
        [Parameter(Mandatory)]
        [string[]]$Paths,
        [Parameter(Mandatory)]
        [string[]]$Patterns
    )

    $existingTargets = @()
    foreach ($pathValue in $Paths) {
        $resolvedPath = Resolve-RepoPath -RepoRoot $repoRoot -Path $pathValue
        if (Test-Path -LiteralPath $resolvedPath) {
            $existingTargets += $resolvedPath
        }
    }

    if (-not $existingTargets) {
        return @{
            HasMatches = $false
            Output     = @()
        }
    }

    $rg = Get-Command -Name rg -ErrorAction SilentlyContinue
    if ($rg) {
        $arguments = @('-n', '--case-sensitive', '--no-messages')
        foreach ($pattern in $Patterns) {
            $arguments += @('-e', $pattern)
        }
        $arguments += @(
            '--glob', '!**/node_modules/**',
            '--glob', '!**/out/**',
            '--glob', '!.git/**'
        )
        $arguments += $existingTargets

        $output = & $rg.Source @arguments 2>&1
        $exitCode = $LASTEXITCODE
        if ($exitCode -gt 1) {
            throw "rg execution failed: $($output -join [Environment]::NewLine)"
        }

        return @{
            HasMatches = ($exitCode -eq 0)
            Output     = @($output | ForEach-Object { $_.ToString() })
        }
    }

    $regex = [string]::Join('|', ($Patterns | ForEach-Object {
                $dotNetPattern = $_.Replace('[[:space:]]', '\s')
                "($dotNetPattern)"
            }))
    $targetFiles = Get-SearchTargetPaths -Paths $Paths
    if (-not $targetFiles) {
        return @{
            HasMatches = $false
            Output     = @()
        }
    }

    $patternHits = Select-String -Path $targetFiles -Pattern $regex -CaseSensitive -ErrorAction SilentlyContinue
    if (-not $patternHits) {
        return @{
            HasMatches = $false
            Output     = @()
        }
    }

    $outputLines = foreach ($match in $patternHits) {
        $relativePath = Get-RepoRelativePath -RepoRoot $repoRoot -Path $match.Path
        '{0}:{1}:{2}' -f $relativePath, $match.LineNumber, $match.Line.TrimEnd()
    }

    return @{
        HasMatches = $true
        Output     = $outputLines
    }
}

function Assert-NoMatches {
    param(
        [Parameter(Mandatory)]
        [string]$FailureBanner,
        [Parameter(Mandatory)]
        [string]$SuccessBanner,
        [Parameter(Mandatory)]
        [string[]]$Paths,
        [Parameter(Mandatory)]
        [string[]]$Patterns
    )

    $result = Get-CollectMatchesResult -Paths $Paths -Patterns $Patterns
    if ($result.HasMatches) {
        Write-Host $FailureBanner
        foreach ($line in $result.Output) {
            Write-Host $line
        }
        exit 1
    }

    Write-Host $SuccessBanner
}

function Assert-ContainsFragments {
    param(
        [Parameter(Mandatory)]
        [string]$Text,
        [Parameter(Mandatory)]
        [string[]]$Fragments,
        [Parameter(Mandatory)]
        [string]$FailurePrefix
    )

    $missing = @()
    foreach ($fragment in $Fragments) {
        if (-not $Text.Contains($fragment)) {
            $missing += $fragment
        }
    }

    if ($missing.Count -gt 0) {
        Write-Host $FailurePrefix
        foreach ($fragment in $missing) {
            Write-Host $fragment
        }
        exit 1
    }
}

$engineCefPatterns = @(
    '#include[[:space:]]+[<"]include/cef',
    'CefRefPtr',
    'CefBrowser',
    'CefClient',
    'CefApp',
    'cef_[A-Za-z0-9_]+'
)

$engineShellBoundaryPatterns = @(
    '#include[[:space:]]+[<"]include/cef',
    'CefRefPtr',
    'CefBrowser',
    'CefClient',
    'CefApp',
    'cef_[A-Za-z0-9_]+',
    '#include[[:space:]]+[<"]windows\.h[>"]',
    '#include[[:space:]]+[<"]shells/'
)

switch ($selectedModes[0]) {
    'inventory_engine_cef_leak' {
        $inventory = Get-CollectMatchesResult -Paths @('engine') -Patterns $engineCefPatterns
        $payload = "engine_cef_leak_inventory`n"
        if ($inventory.HasMatches -and $inventory.Output.Count -gt 0) {
            $payload += ($inventory.Output -join [Environment]::NewLine)
        }
        else {
            $payload += 'none'
        }
        Write-Report -Payload $payload -PathValue $ReportPath
    }

    'enforce_engine_cef_leak' {
        Assert-NoMatches -FailureBanner 'Engine CEF leak violations found:' `
            -SuccessBanner 'Engine CEF leak check passed.' `
            -Paths @('engine') `
            -Patterns $engineCefPatterns
    }

    'enforce_path_ownership' {
        Assert-NoMatches -FailureBanner 'Engine path ownership violations found:' `
            -SuccessBanner 'Path ownership rules check passed.' `
            -Paths @('engine') `
            -Patterns $engineShellBoundaryPatterns

        $retiredShellPaths = @(
            'src/app/cef',
            'src/app/win',
            'src/app/main.cc',
            'src/runner/main.cc',
            'src/bridge/devtools_client.cc',
            'src/bridge/devtools_client.h'
        )
        $existingRetired = @(
            $retiredShellPaths |
            Where-Object {
                Test-Path -LiteralPath (Resolve-RepoPath -RepoRoot $repoRoot -Path $_)
            }
        )

        if ($existingRetired.Count -gt 0) {
            Write-Host 'Retired src shell paths found:'
            foreach ($pathValue in $existingRetired) {
                Write-Host $pathValue
            }
            exit 1
        }

        $srcRoot = Resolve-RepoPath -RepoRoot $repoRoot -Path 'src'
        if (Test-Path -LiteralPath $srcRoot) {
            $retiredSrcFiles = Get-ChildItem -LiteralPath $srcRoot -File -Recurse -ErrorAction Stop |
            Where-Object { $_.Name -ne '.gitkeep' } |
            Select-Object -ExpandProperty FullName
            if ($retiredSrcFiles.Count -gt 0) {
                Write-Host 'Retired src ownership violations found:'
                foreach ($filePath in $retiredSrcFiles) {
                    Write-Host (Get-RepoRelativePath -RepoRoot $repoRoot -Path $filePath)
                }
                exit 1
            }
        }

        Write-Host 'Path ownership rules check passed.'
    }

    'enforce_core_archive_independence' {
        Assert-NoMatches -FailureBanner 'Core archive independence violations found:' `
            -SuccessBanner 'Core archive independence check passed.' `
            -Paths @('engine', 'tools/runner-core', 'tools/runner-common') `
            -Patterns @(
            'CefZipDirectory',
            'CefZipReader',
            'CefStreamReader'
        )
    }

    'enforce_core_runner_cross_platform_paths' {
        Assert-NoMatches -FailureBanner 'Core runner cross-platform violations found:' `
            -SuccessBanner 'Core runner cross-platform check passed.' `
            -Paths @('tools/runner-core', 'tools/runner-common') `
            -Patterns @('#include[[:space:]]+[<"]windows\.h[>"]')
    }

    'enforce_cross_platform_delete_semantics' {
        Assert-NoMatches -FailureBanner 'Cross-platform delete semantic violations found:' `
            -SuccessBanner 'Cross-platform delete semantic check passed.' `
            -Paths @('engine', 'tools/runner-core', 'tools/runner-common') `
            -Patterns @(
            'prefer_recycle_bin',
            'SHFileOperationW',
            'FOF_ALLOWUNDO',
            'move path to recycle bin'
        )
    }

    'enforce_build_graph_consistency' {
        $cmakeFile = Resolve-RepoPath -RepoRoot $repoRoot -Path 'CMakeLists.txt'
        $presetFile = Resolve-RepoPath -RepoRoot $repoRoot -Path 'CMakePresets.json'
        $coreWorkflowFile = Resolve-RepoPath -RepoRoot $repoRoot -Path '.github/workflows/core-headless.yml'
        $e2eWorkflowFile = Resolve-RepoPath -RepoRoot $repoRoot -Path '.github/workflows/e2e.yml'

        foreach ($requiredFile in @($cmakeFile, $presetFile, $coreWorkflowFile, $e2eWorkflowFile)) {
            if (-not (Test-Path -LiteralPath $requiredFile)) {
                throw "Build graph consistency check failed: required file is missing: $requiredFile"
            }
        }

        $cmakeText = Get-Content -Path $cmakeFile -Raw -Encoding utf8
        $presetText = Get-Content -Path $presetFile -Raw -Encoding utf8
        $coreWorkflowText = Get-Content -Path $coreWorkflowFile -Raw -Encoding utf8
        $e2eWorkflowText = Get-Content -Path $e2eWorkflowFile -Raw -Encoding utf8

        Assert-ContainsFragments -Text $cmakeText `
            -Fragments @(
            'option(AW_BUILD_CEF_SHELL',
            'option(AW_BUILD_HEADLESS_SHELL',
            'include(CTest)',
            'include(CPack)',
            'add_executable(IntegritellentRunnerCore',
            'install(TARGETS Integritellent IntegritellentRunner'
        ) `
            -FailurePrefix 'Build graph consistency check failed. Missing CMake fragments:'

        if ($cmakeText.Contains('option(AW_FETCH_CEF')) {
            Write-Host 'Build graph consistency check failed: AW_FETCH_CEF dead-path configuration remains in CMakeLists.txt'
            exit 1
        }

        $forbiddenCoreFragments = @(
            '${AW_ROOT_DIR}/src',
            'src/store/',
            'src/integrations/',
            'src/audit/',
            'src/util/',
            'src/bridge/',
            'src/app/cef/',
            'src/app/win/',
            'src/app/main.cc',
            'src/runner/main.cc',
            'src/bridge/devtools_client'
        )
        foreach ($fragment in $forbiddenCoreFragments) {
            if ($cmakeText.Contains($fragment)) {
                Write-Host "Build graph consistency check failed: retired src path remains in CMakeLists.txt: $fragment"
                exit 1
            }
        }

        Assert-ContainsFragments -Text $presetText `
            -Fragments @(
            '"generator": "Ninja"',
            '"toolchainFile": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"',
            '"name": "ninja-test-release"',
            '"name": "ninja-selfcheck-release"',
            '"name": "ninja-package-release-cef"',
            '"name": "ninja-release-swift-shell"',
            '"name": "ninja-build-release-swift-shell"',
            '"name": "ninja-workflow-release-swift-shell"',
            '"name": "ninja-workflow-release"',
            '"name": "ninja-workflow-release-cef-package"',
            '"AW_BUILD_CEF_SHELL": "OFF"',
            '"AW_BUILD_HEADLESS_SHELL": "ON"',
            '"AW_BUILD_SWIFT_SHELL": "OFF"'
        ) `
            -FailurePrefix 'Build graph consistency check failed. Missing preset fragments:'

        if (-not ($presetText -match '(?s)"name"\s*:\s*"ninja-debug-cef".*?"condition"\s*:\s*\{.*?"lhs"\s*:\s*"\$\{hostSystemName\}".*?"rhs"\s*:\s*"Windows"')) {
            Write-Host 'Build graph consistency check failed: ninja-debug-cef preset must be gated by hostSystemName == Windows.'
            exit 1
        }

        if (-not ($presetText -match '(?s)"name"\s*:\s*"ninja-release-cef".*?"condition"\s*:\s*\{.*?"lhs"\s*:\s*"\$\{hostSystemName\}".*?"rhs"\s*:\s*"Windows"')) {
            Write-Host 'Build graph consistency check failed: ninja-release-cef preset must be gated by hostSystemName == Windows.'
            exit 1
        }

        if (-not ($presetText -match '(?s)"name"\s*:\s*"ninja-debug-swift-shell".*?"condition"\s*:\s*\{.*?"lhs"\s*:\s*"\$\{hostSystemName\}".*?"rhs"\s*:\s*"Darwin"')) {
            Write-Host 'Build graph consistency check failed: ninja-debug-swift-shell preset must be gated by hostSystemName == Darwin.'
            exit 1
        }

        if (-not ($presetText -match '(?s)"name"\s*:\s*"ninja-release-swift-shell".*?"condition"\s*:\s*\{.*?"lhs"\s*:\s*"\$\{hostSystemName\}".*?"rhs"\s*:\s*"Darwin"')) {
            Write-Host 'Build graph consistency check failed: ninja-release-swift-shell preset must be gated by hostSystemName == Darwin.'
            exit 1
        }

        if ($presetText.Contains('"generator": "Visual Studio')) {
            Write-Host 'Build graph consistency check failed: Visual Studio generator preset remains in CMakePresets.json'
            exit 1
        }

        Assert-ContainsFragments -Text $coreWorkflowText `
            -Fragments @(
            'windows-latest',
            'ubuntu-latest',
            'macos-latest',
            'shell: pwsh',
            'cmake --workflow --preset ninja-workflow-release',
            './scripts/check_boundaries.ps1 -InventoryEngineCefLeakPaths'
        ) `
            -FailurePrefix 'Build graph consistency check failed. Missing core workflow fragments:'

        if ($coreWorkflowText.Contains('ninja-workflow-release-cef') -or $coreWorkflowText.Contains('ninja-debug-cef') -or $coreWorkflowText.Contains('ninja-release-cef')) {
            Write-Host 'Build graph consistency check failed: core-headless workflow must not reference CEF presets.'
            exit 1
        }

        Assert-ContainsFragments -Text $e2eWorkflowText `
            -Fragments @(
            "vars.AW_ENABLE_CEF_E2E == 'true'",
            'runs-on: windows-latest',
            'shell: pwsh',
            'cmake --workflow --preset ninja-workflow-release-cef',
            'cpack --preset ninja-package-release-cef',
            './scripts/check_boundaries.ps1 -InventoryEngineCefLeakPaths'
        ) `
            -FailurePrefix 'Build graph consistency check failed. Missing optional CEF workflow fragments:'

        foreach ($workflowText in @($coreWorkflowText, $e2eWorkflowText)) {
            if ($workflowText.Contains('shell: bash') -or $workflowText.Contains('.sh')) {
                Write-Host 'Build graph consistency check failed: bash-specific workflow logic remains.'
                exit 1
            }
        }

        # Structural ownership: CEF source lists must not absorb engine/*
        # (kernel code silently vanishing from the cross-platform core lane),
        # and core source lists must not absorb shells/*.
        $sourceListPattern = [regex]'set\((INTEGRI_[A-Z_]+_SOURCES)\s*(?<body>[^)]*)\)'
        foreach ($match in $sourceListPattern.Matches($cmakeText)) {
            $listName = $match.Groups[1].Value
            $body = $match.Groups['body'].Value
            $entries = $body -split '\s+' | Where-Object { $_ }
            foreach ($entry in $entries) {
                $normalized = $entry -replace '"', '' -replace '\$\{AW_ROOT_DIR\}/', ''
                if ($listName -like 'INTEGRI_CEF_*' -and $normalized -like 'engine/*') {
                    Write-Host "Build graph consistency check failed: $listName owns engine source: $normalized"
                    exit 1
                }
                if ($listName -notlike 'INTEGRI_CEF_*' -and $normalized -like 'shells/cef-shell/*') {
                    Write-Host "Build graph consistency check failed: core list $listName owns CEF shell source: $normalized"
                    exit 1
                }
            }
        }

        Write-Host 'Build graph consistency check passed.'
    }
}
