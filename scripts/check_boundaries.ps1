param(
    [switch]$InventoryEngineCefLeakPaths,
    [switch]$EnforceEngineCefLeakPaths,
    [switch]$EnforcePathOwnershipRules,
    [switch]$EnforceCoreArchiveIndependence,
    [switch]$EnforceCoreRunnerCrossPlatformPaths,
    [switch]$EnforceCrossPlatformDeleteSemantics,
    [switch]$EnforceBuildGraphConsistency,
    [string]$ReportPath = ""
)

$ErrorActionPreference = "Stop"

function Resolve-RepoRoot {
    $here = Split-Path -Parent $PSCommandPath
    return (Resolve-Path (Join-Path $here "..")).Path
}

function Format-RelativePath {
    param([string]$Path)
    $repoRoot = (Get-Location).Path
    $relative = [System.IO.Path]::GetRelativePath($repoRoot, $Path)
    return $relative.Replace('\\', '/')
}

function Get-SearchFiles {
    param([string[]]$PathRoots)

    $files = @()
    foreach ($root in $PathRoots) {
        if (-not (Test-Path $root)) {
            continue
        }

        $item = Get-Item $root
        if ($item.PSIsContainer) {
            $candidateFiles = Get-ChildItem -Path $root -Recurse -File -ErrorAction SilentlyContinue |
            Where-Object {
                $_.FullName -notmatch '[\\/](node_modules|out|\.git)([\\/]|$)'
            }
            $files += $candidateFiles
            continue
        }

        $files += $item
    }

    return $files
}

function Invoke-PatternSearch {
    param(
        [string[]]$Patterns,
        [string[]]$PathRoots
    )

    $existingRoots = @()
    foreach ($root in $PathRoots) {
        if (Test-Path $root) {
            $existingRoots += $root
        }
    }

    if ($existingRoots.Count -eq 0) {
        return @()
    }

    $rg = Get-Command rg -ErrorAction SilentlyContinue
    if ($rg) {
        $args = @('-n', '-S', '--no-messages')
        foreach ($pattern in $Patterns) {
            $args += @('-e', $pattern)
        }
        $args += @(
            '--glob', '!**/node_modules/**',
            '--glob', '!**/out/**',
            '--glob', '!.git/**'
        )
        $args += $existingRoots

        $output = & $rg.Source @args
        $rc = $LASTEXITCODE
        if ($rc -eq 0) {
            return @($output)
        }
        if ($rc -eq 1) {
            return @()
        }
        throw "rg execution failed while scanning boundary patterns"
    }

    $regex = ($Patterns | ForEach-Object { "($_)" }) -join '|'
    $results = @()
    $files = Get-SearchFiles -PathRoots $existingRoots

    foreach ($file in $files) {
        $matches = Select-String -Path $file.FullName -Pattern $regex -CaseSensitive -ErrorAction SilentlyContinue
        foreach ($match in $matches) {
            $rel = Format-RelativePath -Path $match.Path
            $line = $match.Line.TrimEnd()
            $results += "${rel}:$($match.LineNumber):$line"
        }
    }

    return $results
}

function Write-InventoryReport {
    param(
        [string[]]$Lines,
        [string]$Path
    )

    if ($Path) {
        $parent = Split-Path -Parent $Path
        if ($parent) {
            New-Item -ItemType Directory -Force -Path $parent | Out-Null
        }
        $Lines | Set-Content -Path $Path -Encoding UTF8
        Write-Host "Inventory report written to $Path"
        return
    }

    $Lines | ForEach-Object { Write-Host $_ }
}

function Fail-OnMatches {
    param(
        [string[]]$Matches,
        [string]$FailureBanner,
        [string]$SuccessBanner,
        [string]$FailureMessage
    )

    if ($Matches.Count -gt 0) {
        Write-Host $FailureBanner
        $Matches | ForEach-Object { Write-Host $_ }
        throw $FailureMessage
    }

    Write-Host $SuccessBanner
}

$modeSwitches = @(
    $InventoryEngineCefLeakPaths,
    $EnforceEngineCefLeakPaths,
    $EnforcePathOwnershipRules,
    $EnforceCoreArchiveIndependence,
    $EnforceCoreRunnerCrossPlatformPaths,
    $EnforceCrossPlatformDeleteSemantics,
    $EnforceBuildGraphConsistency
)

$selectedModes = ($modeSwitches | Where-Object { $_ }).Count
if ($selectedModes -ne 1) {
    throw "Exactly one mode switch must be specified."
}

$repoRoot = Resolve-RepoRoot
Push-Location $repoRoot
try {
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

    if ($InventoryEngineCefLeakPaths) {
        $matches = Invoke-PatternSearch -Patterns $engineCefPatterns -PathRoots @('engine')
        $reportLines = @('engine_cef_leak_inventory')
        if ($matches.Count -eq 0) {
            $reportLines += 'none'
        }
        else {
            $reportLines += $matches
        }

        Write-InventoryReport -Lines $reportLines -Path $ReportPath
        exit 0
    }

    if ($EnforceEngineCefLeakPaths) {
        $matches = Invoke-PatternSearch -Patterns $engineCefPatterns -PathRoots @('engine')
        Fail-OnMatches `
            -Matches $matches `
            -FailureBanner 'Engine CEF leak violations found:' `
            -SuccessBanner 'Engine CEF leak check passed.' `
            -FailureMessage 'Engine CEF leak gate failed.'
        exit 0
    }

    if ($EnforcePathOwnershipRules) {
        $matches = Invoke-PatternSearch -Patterns $engineShellBoundaryPatterns -PathRoots @('engine')
        if ($matches.Count -gt 0) {
            Write-Host 'Engine path ownership violations found:'
            $matches | ForEach-Object { Write-Host $_ }
            throw 'Path ownership rules check failed.'
        }

        $retiredShellPaths = @(
            'src/app/cef',
            'src/app/win',
            'src/app/main.cc',
            'src/runner/main.cc',
            'src/bridge/devtools_client.cc',
            'src/bridge/devtools_client.h'
        )

        $existingRetired = @()
        foreach ($path in $retiredShellPaths) {
            if (Test-Path $path) {
                $existingRetired += $path
            }
        }

        if ($existingRetired.Count -gt 0) {
            Write-Host 'Retired src shell paths found:'
            $existingRetired | ForEach-Object { Write-Host $_ }
            throw 'Path ownership rules check failed.'
        }

        if (Test-Path 'src') {
            $retiredSrcFiles = Get-ChildItem -Path 'src' -Recurse -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -ne '.gitkeep' } |
            ForEach-Object { Format-RelativePath -Path $_.FullName }

            if ($retiredSrcFiles.Count -gt 0) {
                Write-Host 'Retired src ownership violations found:'
                $retiredSrcFiles | ForEach-Object { Write-Host $_ }
                throw 'Path ownership rules check failed.'
            }
        }

        Write-Host 'Path ownership rules check passed.'
        exit 0
    }

    if ($EnforceCoreArchiveIndependence) {
        $patterns = @(
            'CefZipDirectory',
            'CefZipReader',
            'CefStreamReader'
        )
        $matches = Invoke-PatternSearch -Patterns $patterns -PathRoots @('engine', 'tools/runner-core', 'tools/runner-common')
        Fail-OnMatches `
            -Matches $matches `
            -FailureBanner 'Core archive independence violations found:' `
            -SuccessBanner 'Core archive independence check passed.' `
            -FailureMessage 'Core archive independence gate failed.'
        exit 0
    }

    if ($EnforceCoreRunnerCrossPlatformPaths) {
        $patterns = @(
            '#include[[:space:]]+[<"]windows\.h[>"]'
        )
        $matches = Invoke-PatternSearch -Patterns $patterns -PathRoots @('tools/runner-core', 'tools/runner-common')
        Fail-OnMatches `
            -Matches $matches `
            -FailureBanner 'Core runner cross-platform violations found:' `
            -SuccessBanner 'Core runner cross-platform check passed.' `
            -FailureMessage 'Core runner cross-platform gate failed.'
        exit 0
    }

    if ($EnforceCrossPlatformDeleteSemantics) {
        $patterns = @(
            'prefer_recycle_bin',
            'SHFileOperationW',
            'FOF_ALLOWUNDO',
            'move path to recycle bin'
        )
        $matches = Invoke-PatternSearch -Patterns $patterns -PathRoots @('engine', 'tools/runner-core', 'tools/runner-common')
        Fail-OnMatches `
            -Matches $matches `
            -FailureBanner 'Cross-platform delete semantic violations found:' `
            -SuccessBanner 'Cross-platform delete semantic check passed.' `
            -FailureMessage 'Cross-platform delete semantic gate failed.'
        exit 0
    }

    if ($EnforceBuildGraphConsistency) {
        $cmakeFile = 'CMakeLists.txt'
        $presetFile = 'CMakePresets.json'
        $coreWorkflowFile = '.github/workflows/core-headless.yml'
        $e2eWorkflowFile = '.github/workflows/e2e.yml'

        foreach ($required in @($cmakeFile, $presetFile, $coreWorkflowFile, $e2eWorkflowFile)) {
            if (-not (Test-Path $required)) {
                throw "Build graph consistency check failed: required file is missing: $required"
            }
        }

        $cmakeText = Get-Content -Path $cmakeFile -Raw
        $presetText = Get-Content -Path $presetFile -Raw
        $coreWorkflowText = Get-Content -Path $coreWorkflowFile -Raw
        $e2eWorkflowText = Get-Content -Path $e2eWorkflowFile -Raw

        $requiredCmakeFragments = @(
            'option(AW_BUILD_CEF_SHELL',
            'option(AW_BUILD_HEADLESS_SHELL',
            'add_executable(IntegritellentRunnerCore',
            'if (AW_BUILD_CEF_SHELL AND AW_CEF_AVAILABLE)'
        )

        $missingCmake = @()
        foreach ($fragment in $requiredCmakeFragments) {
            if (-not $cmakeText.Contains($fragment)) {
                $missingCmake += $fragment
            }
        }

        if ($cmakeText.Contains('message(FATAL_ERROR "CEF not found')) {
            throw 'Build graph consistency check failed: unconditional CEF fatal remains in CMakeLists.txt'
        }

        $forbiddenCoreFragments = @(
            "`n`${AW_ROOT_DIR}/src",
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

        if ($cmakeText.Contains('add_executable(IntegritellentRunnerCore')) {
            foreach ($fragment in $forbiddenCoreFragments) {
                if ($cmakeText.Contains($fragment)) {
                    throw "Build graph consistency check failed: retired src path remains in CMakeLists.txt: $fragment"
                }
            }
        }

        if ($missingCmake.Count -gt 0) {
            Write-Host 'Build graph consistency check failed. Missing fragments:'
            $missingCmake | ForEach-Object { Write-Host $_ }
            throw 'Build graph consistency check failed.'
        }

        $requiredPresetFragments = @(
            '"generator": "Ninja"',
            '"name": "ninja-debug"',
            '"name": "ninja-release"',
            '"AW_BUILD_CEF_SHELL": "OFF"',
            '"AW_BUILD_HEADLESS_SHELL": "ON"'
        )

        $missingPresets = @()
        foreach ($fragment in $requiredPresetFragments) {
            if (-not $presetText.Contains($fragment)) {
                $missingPresets += $fragment
            }
        }

        if ($presetText.Contains('"generator": "Visual Studio')) {
            throw 'Build graph consistency check failed: Visual Studio generator preset remains in CMakePresets.json'
        }

        if ($missingPresets.Count -gt 0) {
            Write-Host 'Build graph consistency check failed. Missing preset fragments:'
            $missingPresets | ForEach-Object { Write-Host $_ }
            throw 'Build graph consistency check failed.'
        }

        $requiredCoreWorkflowFragments = @(
            'windows-latest',
            'ubuntu-latest',
            'macos-latest',
            'out/build-core',
            'IntegritellentRunnerCore'
        )

        $missingCoreWorkflow = @()
        foreach ($fragment in $requiredCoreWorkflowFragments) {
            if (-not $coreWorkflowText.Contains($fragment)) {
                $missingCoreWorkflow += $fragment
            }
        }

        if ($missingCoreWorkflow.Count -gt 0) {
            Write-Host 'Build graph consistency check failed. Missing core workflow fragments:'
            $missingCoreWorkflow | ForEach-Object { Write-Host $_ }
            throw 'Build graph consistency check failed.'
        }

        $requiredE2eWorkflowFragments = @(
            "vars.AW_ENABLE_CEF_E2E == 'true'",
            'out/build-cef',
            '-BuildCefShell'
        )

        $missingE2eWorkflow = @()
        foreach ($fragment in $requiredE2eWorkflowFragments) {
            if (-not $e2eWorkflowText.Contains($fragment)) {
                $missingE2eWorkflow += $fragment
            }
        }

        if ($missingE2eWorkflow.Count -gt 0) {
            Write-Host 'Build graph consistency check failed. Missing optional CEF workflow fragments:'
            $missingE2eWorkflow | ForEach-Object { Write-Host $_ }
            throw 'Build graph consistency check failed.'
        }

        Write-Host 'Build graph consistency check passed.'
        exit 0
    }
}
finally {
    Pop-Location
}