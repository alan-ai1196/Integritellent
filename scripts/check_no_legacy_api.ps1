param(
  [switch]$EnforceDesktopWritePaths,
  [switch]$EnforceWorldEnvelopeClientPaths,
  [switch]$EnforceWorldActionHelperPaths,
  [switch]$EnforcePluginCapabilityHelperPaths,
  [switch]$EnforceHandlerManifestReadPaths,
  [switch]$EnforceCapabilityClientPaths,
  [switch]$EnforceDomainCommandClientPaths,
  [switch]$EnforceDomainCommandHelperPaths,
  [switch]$EnforceDomainQueryClientPaths,
  [switch]$EnforceInfrastructureCommandClientPaths,
  [switch]$EnforceInfrastructureQueryClientPaths,
  [switch]$EnforceLiveRuntimeHelperPaths,
  [switch]$EnforceWorkspaceDomainQueryClientPaths,
  [switch]$EnforceEngineCefLeakPaths,
  [switch]$EnforcePathOwnershipRules,
  [switch]$EnforceCoreArchiveIndependence,
  [switch]$EnforceCoreRunnerCrossPlatformPaths,
  [switch]$EnforceCrossPlatformDeleteSemantics,
  [switch]$EnforceBuildGraphConsistency,
  [switch]$InventoryOnly,
  [switch]$InventoryWorldEnvelopeClientPaths,
  [switch]$InventoryWorldActionHelperPaths,
  [switch]$InventoryPluginCapabilityHelperPaths,
  [switch]$InventoryHandlerManifestReadPaths,
  [switch]$InventoryCapabilityClientPaths,
  [switch]$InventoryDomainCommandClientPaths,
  [switch]$InventoryDomainCommandHelperPaths,
  [switch]$InventoryDomainQueryClientPaths,
  [switch]$InventoryInfrastructureCommandClientPaths,
  [switch]$InventoryInfrastructureQueryClientPaths,
  [switch]$InventoryLiveRuntimeHelperPaths,
  [switch]$InventoryWorkspaceDomainQueryClientPaths,
  [switch]$InventoryEngineCefLeakPaths,
  [string]$ReportPath = ""
)

$ErrorActionPreference = "Stop"

$targets = @("apps", "src", "scripts", ".github")
$sharedGlobs = @(
  "--glob", "!apps/ui/dist/**",
  "--glob", "!out/**",
  "--glob", "!docs/**",
  "--glob", "!.git/**"
)

function Get-TargetFiles {
  $files = @()
  foreach ($target in $targets) {
    if (-not (Test-Path $target)) {
      continue
    }
    $files += Get-ChildItem -Path $target -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object {
        $path = $_.FullName.Replace('\', '/')
        $path -notmatch '/apps/ui/dist/' -and
        $path -notmatch '/out/' -and
        $path -notmatch '/docs/' -and
        $path -notmatch '/\.git/'
      }
  }
  return $files
}

function Invoke-SelectStringPatterns {
  param(
    [string[]]$Patterns
  )

  $regex = ($Patterns | ForEach-Object { "(?:$_)" }) -join "|"
  $matches = @()
  foreach ($file in Get-TargetFiles) {
    $fileMatches = Select-String -Path $file.FullName -Pattern $regex -AllMatches -CaseSensitive -ErrorAction SilentlyContinue
    foreach ($match in $fileMatches) {
      $matches += "{0}:{1}:{2}" -f $match.Path, $match.LineNumber, $match.Line.Trim()
    }
  }
  return $matches
}

function Invoke-PatternSearch {
  param(
    [string[]]$Patterns
  )

  $rg = Get-Command rg -ErrorAction SilentlyContinue
  if (-not $rg) {
    return @(Invoke-SelectStringPatterns -Patterns $Patterns)
  }

  $existingTargets = @(Get-ExistingPathRoots -PathRoots $targets)
  if ($existingTargets.Count -eq 0) {
    return @()
  }

  $rgArgs = @("-n", "-S")
  foreach ($pattern in $Patterns) {
    $rgArgs += @("-e", $pattern)
  }
  $rgArgs += $existingTargets
  $rgArgs += $sharedGlobs

  $matches = & $rg.Source @rgArgs
  $exit = $LASTEXITCODE
  if ($exit -gt 1) {
    throw "rg execution failed with exit code $exit"
  }

  if ($exit -eq 0) {
    return @($matches)
  }

  return @()
}

function Get-PathFiles {
  param(
    [string[]]$PathRoots,
    [string[]]$ExcludeRegexes = @()
  )

  $files = @()
  foreach ($root in $PathRoots) {
    if (-not (Test-Path $root)) {
      continue
    }
    $files += Get-ChildItem -Path $root -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object {
        $path = $_.FullName.Replace('\', '/')
        foreach ($exclude in $ExcludeRegexes) {
          if ($path -match $exclude) {
            return $false
          }
        }
        return $true
      }
  }
  return $files
}

function Get-ExistingPathRoots {
  param(
    [string[]]$PathRoots
  )

  $existing = @()
  foreach ($root in $PathRoots) {
    if ($root -and (Test-Path $root)) {
      $existing += $root
    }
  }
  return @($existing | Select-Object -Unique)
}

function Invoke-PatternSearchInPaths {
  param(
    [string[]]$Patterns,
    [string[]]$PathRoots,
    [string[]]$ExcludeRegexes = @(),
    [string[]]$ExtraRgGlobs = @()
  )

  $rg = Get-Command rg -ErrorAction SilentlyContinue
  if (-not $rg) {
    $regex = ($Patterns | ForEach-Object { "(?:$_)" }) -join "|"
    $matches = @()
    foreach ($file in Get-PathFiles -PathRoots $PathRoots -ExcludeRegexes $ExcludeRegexes) {
      $fileMatches = Select-String -Path $file.FullName -Pattern $regex -AllMatches -CaseSensitive -ErrorAction SilentlyContinue
      foreach ($match in $fileMatches) {
        $matches += "{0}:{1}:{2}" -f $match.Path, $match.LineNumber, $match.Line.Trim()
      }
    }
    return $matches
  }

  $existingRoots = @(Get-ExistingPathRoots -PathRoots $PathRoots)
  if ($existingRoots.Count -eq 0) {
    return @()
  }

  $rgArgs = @("-n", "-S")
  foreach ($pattern in $Patterns) {
    $rgArgs += @("-e", $pattern)
  }
  $rgArgs += $existingRoots
  foreach ($glob in $ExtraRgGlobs) {
    $rgArgs += @("--glob", $glob)
  }

  $matches = & $rg.Source @rgArgs
  $exit = $LASTEXITCODE
  if ($exit -gt 1) {
    throw "rg execution failed with exit code $exit"
  }

  if ($exit -eq 0) {
    return @($matches)
  }

  return @()
}

$gatePatterns = @(
  '"app\.setUiSettings"',
  '"app\.getUiSettings"',
  '"state\.getWorkbenchState"',
  '"tab\.[A-Za-z]+"',
  '"pane\.[A-Za-z]+"',
  '"desktop\.createPaneSnapshot"',
  '"desktop\.listPaneSnapshots"',
  '"desktop\.restorePaneSnapshot"',
  '"plugin\.list"',
  '"plugin\.getSettings"',
  '"plugin\.setSettings"',
  '"plugin\.settings\.get"',
  '"plugin\.settings\.set"',
  '"registry\.listPlugins"',
  '"storage\.getGovernance"',
  '"storage\.runGc"',
  '"workspace\.freezeNow"',
  '"workspace\.restoreSnapshot"',
  '"workspace\.pinSnapshot"',
  '"workspace\.deleteSnapshot"',
  '"workspace\.reindexLogs"',
  '"workspace\.createSnapshot"',
  '"workspace\.reindex"',
  '"share\.exportTemplate"',
  '"share\.importTemplate"',
  '"templates\.list"',
  '"shell\.tabs\.list"',
  '"shell\.panes\.reorderZ"',
  '"app\.requestExit"',
  '"diagnostics\.exportSupportBundle"',
  '"shell\.pickFolder"',
  '"filesystem\.openPath"',
  '"shell\.openFolder"',
  '\bmethod == "openUrl"',
  '"workspace\.getLayoutState"',
  '\bmethod == "setSafeModeOverride"',
  'nativeCall\([^\r\n]*"setSafeModeOverride"',
  '"live\.attach"',
  '"live\.setBounds"',
  '"live\.detach"',
  '"live\.navigate"',
  '"live\.back"',
  '"live\.forward"',
  '"live\.reload"',
  '"live\.stop"',
  '"live\.restoreScroll"',
  '"offline\.cacheNow"',
  '"offline\.cancel"',
  '\bmethod == "ping"',
  'nativeCall\([^\r\n]*"ping"',
  '"app\.getBuildInfo"',
  '\bmethod == "tailLogs"',
  'nativeCall\([^\r\n]*"tailLogs"',
  '"live\.getState"',
  '\bmethod == "getSnapshot"',
  'nativeCall\([^\r\n]*"getSnapshot"',
  '\bmethod == "listInteractables"',
  'nativeCall\([^\r\n]*"listInteractables"',
  '"workspace\.createChildBlock"',
  '"workspace\.moveChildBlock"',
  '"workspace\.updateBlock"',
  '"workspace\.deleteBlock"',
  '"desktop\.listTabs"',
  '"desktop\.reorderTabs"',
  '"desktop\.setActiveTab"',
  '"desktop\.reorderPaneZ"',
  '"desktop\.focusPane"',
  '"vnext\.getState"',
  '"vnext\.applyAction"',
  '"vnext\.subscribeEvents"',
  '"agent\.getState"',
  '"agent\.applyAction"',
  '"agent\.subscribeEvents"',
  '"world\.events\.poll"',
  '"agent\.state\.query"',
  '"agent\.action\.apply"',
  '"agent\.events\.poll"',
  '"agent\.replayActions"',
  '"agent\.configureAudit"',
  '"builtin\.agent\.events\.query"',
  '"builtin\.world\.events\.query"',
  '"collab\.hostStart"',
  '"collab\.lanDiscover"',
  '"collab\.pair"',
  '"collab\.getState"',
  '"collab\.setSitePolicies"',
  '"collab\.requestEnvAccess"',
  '"collab\.pushEvent"',
  '\bTabRow\b',
  '\bPaneRow\b',
  '\bCreateTab\s*\(',
  '\bCreatePane\s*\(',
  '\bGetTab\s*\(',
  '\bGetPane\s*\(',
  '\bListTabs\s*\(',
  '\bListPanes\s*\(',
  '\bUpsertTabRow\s*\(',
  '\bUpsertPaneRow\s*\(',
  '\bDeleteTab\s*\(',
  '\bDeletePane\s*\(',
  '\bReorderTabs\s*\(',
  '\bReorderPanes\s*\('
)

$inventoryPatterns = @(
  '"desktop\.createTab"',
  '"desktop\.createPane"',
  '"desktop\.updateTab"',
  '"desktop\.updatePane"',
  '"desktop\.deleteTab"',
  '"desktop\.deletePane"',
  '"desktop\.delete[A-Za-z]+"'
)

$worldEnvelopeBypassPatterns = @(
  '"world\.state\.query"',
  '"world\.action\.apply"'
)
$worldEnvelopeBypassRoots = @("apps/ui/src")
$worldEnvelopeBypassExcludeRegexes = @(
  '/apps/ui/src/lib/worldContracts\.ts$'
)
$worldEnvelopeBypassExcludeGlobs = @(
  "!apps/ui/src/lib/worldContracts.ts"
)

$worldActionHelperPatterns = @(
  'type:\s*"node\.create"',
  'type:\s*"node\.update"',
  'type:\s*"node\.delete"',
  'type:\s*"edge\.create"',
  'type:\s*"edge\.update"'
)
$worldActionHelperRoots = @("apps/ui/src")
$worldActionHelperExcludeRegexes = @(
  '/apps/ui/src/lib/worldActionContracts\.ts$'
)
$worldActionHelperExcludeGlobs = @(
  "!apps/ui/src/lib/worldActionContracts.ts"
)

$pluginCapabilityHelperPatterns = @(
  '"builtin\.plugin\.registry\.query"',
  '"builtin\.plugin\.settings\.update"',
  '"builtin\.plugin\.command\.invoke"',
  '"builtin\.plugin\.context_action\.invoke"'
)
$pluginCapabilityHelperRoots = @("apps/ui/src")
$pluginCapabilityHelperExcludeRegexes = @(
  '/apps/ui/src/lib/pluginCapabilityContracts\.ts$'
)
$pluginCapabilityHelperExcludeGlobs = @(
  "!apps/ui/src/lib/pluginCapabilityContracts.ts"
)

$handlerManifestReadPatterns = @(
  '\bLoadPluginManifests\s*\(',
  '\bfind_plugin_manifest\b'
)
$handlerManifestReadRoots = @("shells/cef-shell")
$handlerManifestReadExcludeRegexes = @(
  '/shells/cef-shell/runner_main\.cc$',
  '/shells/cef-shell/app_main\.cc$'
)
$handlerManifestReadExcludeGlobs = @(
  "!shells/cef-shell/runner_main.cc",
  "!shells/cef-shell/app_main.cc"
)

$capabilityClientBypassPatterns = @(
  '"capability\.invoke"',
  '"capability\.query"',
  '"registry\.listCapabilities"',
  '"registry\.getCapability"'
)
$capabilityClientBypassRoots = @("apps/ui/src")
$capabilityClientBypassExcludeRegexes = @(
  '/apps/ui/src/lib/capabilityContracts\.ts$'
)
$capabilityClientBypassExcludeGlobs = @(
  "!apps/ui/src/lib/capabilityContracts.ts"
)

$domainCommandBypassPatterns = @(
  'nativeCall[^\r\n]*"env\.create"',
  'nativeCall[^\r\n]*"env\.setDefault"',
  'nativeCall[^\r\n]*"env\.delete"',
  'nativeCall[^\r\n]*"env\.bindPane"',
  'nativeCall[^\r\n]*"shell\.tabs\.setActive"',
  'nativeCall[^\r\n]*"shell\.tabs\.reorder"',
  'nativeCall[^\r\n]*"shell\.panes\.focus"',
  'nativeCall[^\r\n]*"workspace\.create"',
  'nativeCall[^\r\n]*"workspace\.update"',
  'nativeCall[^\r\n]*"workspace\.copy"',
  'nativeCall[^\r\n]*"workspace\.delete"',
  'nativeCall[^\r\n]*"workspace\.setDefault"',
  'nativeCall[^\r\n]*"workspace\.switch"',
  'nativeCall[^\r\n]*"node\.create"',
  'nativeCall[^\r\n]*"node\.move"',
  'nativeCall[^\r\n]*"node\.delete"',
  'nativeCall[^\r\n]*"node\.setContent"',
  'nativeCall[^\r\n]*"node\.setMeta"',
  'nativeCall[^\r\n]*"snapshot\.workspace\.create"',
  'nativeCall[^\r\n]*"snapshot\.workspace\.freeze"',
  'nativeCall[^\r\n]*"snapshot\.workspace\.restore"',
  'nativeCall[^\r\n]*"snapshot\.workspace\.pin"',
  'nativeCall[^\r\n]*"snapshot\.workspace\.delete"',
  'nativeCall[^\r\n]*"snapshot\.pane\.create"',
  'nativeCall[^\r\n]*"snapshot\.pane\.restore"',
  'nativeCall[^\r\n]*"audit\.reindex"',
  'nativeCall[^\r\n]*"env\.create"',
  'nativeCall[^\r\n]*"env\.setDefault"',
  'nativeCall[^\r\n]*"env\.delete"',
  'nativeCall[^\r\n]*"env\.bindPane"',
  'nativeCall[^\r\n]*"share\.exportTemplateSafe"',
  'nativeCall[^\r\n]*"share\.importTemplateSafe"'
)
$domainCommandBypassRoots = @("apps/ui/src")
$domainCommandBypassExcludeRegexes = @(
  '/apps/ui/src/lib/domainCommandContracts\.ts$'
)
$domainCommandBypassExcludeGlobs = @(
  "!apps/ui/src/lib/domainCommandContracts.ts"
)

$domainCommandHelperPatterns = @(
  '"env\.create"',
  '"env\.setDefault"',
  '"env\.delete"',
  '"env\.bindPane"',
  '"workspace\.create"',
  '"workspace\.update"',
  '"workspace\.copy"',
  '"workspace\.delete"',
  '"workspace\.setDefault"',
  '"workspace\.switch"',
  '"shell\.tabs\.setActive"',
  '"shell\.tabs\.reorder"',
  '"shell\.panes\.focus"',
  '"snapshot\.workspace\.freeze"',
  '"snapshot\.workspace\.restore"',
  '"snapshot\.workspace\.pin"',
  '"snapshot\.workspace\.delete"',
  '"snapshot\.pane\.create"',
  '"snapshot\.pane\.restore"',
  '"audit\.reindex"',
  '"share\.exportTemplateSafe"',
  '"share\.importTemplateSafe"',
  'callDomainCommand[^\r\n]*"node\.create"',
  'callDomainCommand[^\r\n]*"node\.move"',
  'callDomainCommand[^\r\n]*"node\.delete"',
  'callDomainCommand[^\r\n]*"node\.setContent"',
  'callDomainCommand[^\r\n]*"node\.setMeta"'
)
$domainCommandHelperRoots = @("apps/ui/src")
$domainCommandHelperExcludeRegexes = @(
  '/apps/ui/src/lib/domainCommandContracts\.ts$',
  '/apps/ui/src/lib/nativeBridge\.ts$'
)
$domainCommandHelperExcludeGlobs = @(
  "!apps/ui/src/lib/domainCommandContracts.ts",
  "!apps/ui/src/lib/nativeBridge.ts"
)

$infrastructureCommandBypassPatterns = @(
  'nativeCall[^\r\n]*"system\.requestExit"',
  'nativeCall[^\r\n]*"diagnostics\.collectBundle"',
  'nativeCall[^\r\n]*"diagnostics\.setSafeModeOverride"',
  'nativeCall[^\r\n]*"shell\.pickDirectory"',
  'nativeCall[^\r\n]*"shell\.pickFile"',
  'nativeCall[^\r\n]*"shell\.openPath"',
  'nativeCall[^\r\n]*"runtime\.cacheNow"',
  'nativeCall[^\r\n]*"runtime\.cancelCache"'
)
$infrastructureCommandBypassRoots = @("apps/ui/src")
$infrastructureCommandBypassExcludeRegexes = @(
  '/apps/ui/src/lib/infrastructureCommandContracts\.ts$'
)
$infrastructureCommandBypassExcludeGlobs = @(
  "!apps/ui/src/lib/infrastructureCommandContracts.ts"
)

$domainQueryBypassPatterns = @(
  'nativeCall[^\r\n]*"env\.list"',
  'nativeCall[^\r\n]*"share\.templates\.list"',
  'nativeCall[^\r\n]*"snapshot\.pane\.list"'
)
$domainQueryBypassRoots = @("apps/ui/src")
$domainQueryBypassExcludeRegexes = @(
  '/apps/ui/src/lib/domainQueryContracts\.ts$'
)
$domainQueryBypassExcludeGlobs = @(
  "!apps/ui/src/lib/domainQueryContracts.ts"
)

$infrastructureQueryBypassPatterns = @(
  'nativeCall[^\r\n]*"system\.ping"',
  'nativeCall[^\r\n]*"system\.getBuildInfo"',
  'nativeCall[^\r\n]*"runtime\.getLiveState"',
  'nativeCall[^\r\n]*"diagnostics\.tailLogs"',
  'nativeCall[^\r\n]*"diagnostics\.getSnapshot"',
  'nativeCall[^\r\n]*"diagnostics\.listInteractables"'
)
$infrastructureQueryBypassRoots = @("apps/ui/src")
$infrastructureQueryBypassExcludeRegexes = @(
  '/apps/ui/src/lib/infrastructureQueryContracts\.ts$'
)
$infrastructureQueryBypassExcludeGlobs = @(
  "!apps/ui/src/lib/infrastructureQueryContracts.ts"
)

$liveRuntimeHelperPatterns = @(
  '"runtime\.attachPane"',
  '"runtime\.setPaneBounds"',
  '"runtime\.detachPane"',
  '"runtime\.navigatePane"',
  '"runtime\.goBack"',
  '"runtime\.goForward"',
  '"runtime\.reloadPane"',
  '"runtime\.stopPane"',
  '"runtime\.restoreScroll"'
)
$liveRuntimeHelperRoots = @("apps/ui/src")
$liveRuntimeHelperExcludeRegexes = @(
  '/apps/ui/src/lib/liveRuntimeContracts\.ts$',
  '/apps/ui/src/lib/infrastructureCommandContracts\.ts$',
  '/apps/ui/src/lib/nativeBridge\.ts$'
)
$liveRuntimeHelperExcludeGlobs = @(
  "!apps/ui/src/lib/liveRuntimeContracts.ts",
  "!apps/ui/src/lib/infrastructureCommandContracts.ts",
  "!apps/ui/src/lib/nativeBridge.ts"
)

$workspaceDomainQueryBypassPatterns = @(
  '"workspace\.list"',
  '"workspace\.get"',
  '"workspace\.listSchemas"',
  '"workspace\.getSchema"',
  '"workspace\.listViews"',
  '"workspace\.getView"',
  '"workspace\.queryView"',
  '"workspace\.listChildren"',
  '"workspace\.queryRuns"',
  '"workspace\.getRunDetail"',
  '"workspace\.getBlock"',
  '"workspace\.getOpStatus"',
  '"workspace\.getIndexerStatus"',
  '"workspace\.getLogEventPayload"'
)
$workspaceDomainQueryBypassRoots = @("apps/ui/src")
$workspaceDomainQueryBypassExcludeRegexes = @(
  '/apps/ui/src/lib/workspaceQueryContracts\.ts$'
)
$workspaceDomainQueryBypassExcludeGlobs = @(
  "!apps/ui/src/lib/workspaceQueryContracts.ts"
)

if ($InventoryOnly) {
  $inventoryMatches = Invoke-PatternSearch -Patterns $inventoryPatterns
  $reportLines = @()
  $reportLines += "legacy_desktop_write_path_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Legacy desktop write paths still exist in runtime targets. Review inventory report before enabling hard fail."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Legacy desktop write path inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceDesktopWritePaths) {
  $inventoryMatches = Invoke-PatternSearch -Patterns $inventoryPatterns
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Legacy desktop write paths found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Legacy desktop write-path gate failed. Remove desktop.create*/update*/delete* runtime calls."
  }

  Write-Host "Legacy desktop write-path gate passed."
  exit 0
}

if ($InventoryWorldActionHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $worldActionHelperPatterns `
    -PathRoots $worldActionHelperRoots `
    -ExcludeRegexes $worldActionHelperExcludeRegexes `
    -ExtraRgGlobs $worldActionHelperExcludeGlobs
  $reportLines = @()
  $reportLines += "world_action_helper_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "World action type strings still exist outside the dedicated helper."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "World action helper inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceWorldActionHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $worldActionHelperPatterns `
    -PathRoots $worldActionHelperRoots `
    -ExcludeRegexes $worldActionHelperExcludeRegexes `
    -ExtraRgGlobs $worldActionHelperExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "World action helper bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "World action helper gate failed. Route node/edge world action types through apps/ui/src/lib/worldActionContracts.ts."
  }

  Write-Host "World action helper gate passed."
  exit 0
}

if ($InventoryPluginCapabilityHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $pluginCapabilityHelperPatterns `
    -PathRoots $pluginCapabilityHelperRoots `
    -ExcludeRegexes $pluginCapabilityHelperExcludeRegexes `
    -ExtraRgGlobs $pluginCapabilityHelperExcludeGlobs
  $reportLines = @()
  $reportLines += "plugin_capability_helper_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Plugin builtin capability ids still exist outside the dedicated helper."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Plugin capability helper inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforcePluginCapabilityHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $pluginCapabilityHelperPatterns `
    -PathRoots $pluginCapabilityHelperRoots `
    -ExcludeRegexes $pluginCapabilityHelperExcludeRegexes `
    -ExtraRgGlobs $pluginCapabilityHelperExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Plugin capability helper bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Plugin capability helper gate failed. Route builtin plugin capability ids through apps/ui/src/lib/pluginCapabilityContracts.ts."
  }

  Write-Host "Plugin capability helper gate passed."
  exit 0
}

if ($InventoryHandlerManifestReadPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $handlerManifestReadPatterns `
    -PathRoots $handlerManifestReadRoots `
    -ExcludeRegexes $handlerManifestReadExcludeRegexes `
    -ExtraRgGlobs $handlerManifestReadExcludeGlobs
  $reportLines = @()
  $reportLines += "handler_manifest_read_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Handler-layer manifest reads still exist."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Handler manifest-read inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceHandlerManifestReadPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $handlerManifestReadPatterns `
    -PathRoots $handlerManifestReadRoots `
    -ExcludeRegexes $handlerManifestReadExcludeRegexes `
    -ExtraRgGlobs $handlerManifestReadExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Handler manifest-read bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Handler manifest-read gate failed. Move raw manifest reads out of shell callback handlers and into plugin runtime normalization services."
  }

  Write-Host "Handler manifest-read gate passed."
  exit 0
}

if ($InventoryWorldEnvelopeClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $worldEnvelopeBypassPatterns `
    -PathRoots $worldEnvelopeBypassRoots `
    -ExcludeRegexes $worldEnvelopeBypassExcludeRegexes `
    -ExtraRgGlobs $worldEnvelopeBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "world_envelope_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct world envelope client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "World envelope client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceWorldEnvelopeClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $worldEnvelopeBypassPatterns `
    -PathRoots $worldEnvelopeBypassRoots `
    -ExcludeRegexes $worldEnvelopeBypassExcludeRegexes `
    -ExtraRgGlobs $worldEnvelopeBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct world envelope client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "World envelope client-path gate failed. Route world.state.query/world.action.apply through apps/ui/src/lib/worldContracts.ts."
  }

  Write-Host "World envelope client-path gate passed."
  exit 0
}

if ($InventoryCapabilityClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $capabilityClientBypassPatterns `
    -PathRoots $capabilityClientBypassRoots `
    -ExcludeRegexes $capabilityClientBypassExcludeRegexes `
    -ExtraRgGlobs $capabilityClientBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "capability_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct capability/registry client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Capability client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceCapabilityClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $capabilityClientBypassPatterns `
    -PathRoots $capabilityClientBypassRoots `
    -ExcludeRegexes $capabilityClientBypassExcludeRegexes `
    -ExtraRgGlobs $capabilityClientBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct capability/registry client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Capability client-path gate failed. Route capability.invoke/capability.query/registry.* through apps/ui/src/lib/capabilityContracts.ts."
  }

  Write-Host "Capability client-path gate passed."
  exit 0
}

if ($InventoryDomainCommandClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainCommandBypassPatterns `
    -PathRoots $domainCommandBypassRoots `
    -ExcludeRegexes $domainCommandBypassExcludeRegexes `
    -ExtraRgGlobs $domainCommandBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "domain_command_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct domain command client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Domain command client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceDomainCommandClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainCommandBypassPatterns `
    -PathRoots $domainCommandBypassRoots `
    -ExcludeRegexes $domainCommandBypassExcludeRegexes `
    -ExtraRgGlobs $domainCommandBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct domain command client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Domain command client-path gate failed. Route explicit workspace/snapshot/audit commands through apps/ui/src/lib/domainCommandContracts.ts."
  }

  Write-Host "Domain command client-path gate passed."
  exit 0
}

if ($InventoryDomainCommandHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainCommandHelperPatterns `
    -PathRoots $domainCommandHelperRoots `
    -ExcludeRegexes $domainCommandHelperExcludeRegexes `
    -ExtraRgGlobs $domainCommandHelperExcludeGlobs
  $reportLines = @()
  $reportLines += "domain_command_helper_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Explicit domain command strings still exist outside the dedicated helper."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Domain command helper inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceDomainCommandHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainCommandHelperPatterns `
    -PathRoots $domainCommandHelperRoots `
    -ExcludeRegexes $domainCommandHelperExcludeRegexes `
    -ExtraRgGlobs $domainCommandHelperExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Domain command helper bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Domain command helper gate failed. Route explicit env/workspace/shell/snapshot/share/audit commands through apps/ui/src/lib/domainCommandContracts.ts."
  }

  Write-Host "Domain command helper gate passed."
  exit 0
}

if ($InventoryInfrastructureCommandClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $infrastructureCommandBypassPatterns `
    -PathRoots $infrastructureCommandBypassRoots `
    -ExcludeRegexes $infrastructureCommandBypassExcludeRegexes `
    -ExtraRgGlobs $infrastructureCommandBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "infrastructure_command_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct infrastructure command client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Infrastructure command client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceInfrastructureCommandClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $infrastructureCommandBypassPatterns `
    -PathRoots $infrastructureCommandBypassRoots `
    -ExcludeRegexes $infrastructureCommandBypassExcludeRegexes `
    -ExtraRgGlobs $infrastructureCommandBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct infrastructure command client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Infrastructure command client-path gate failed. Route explicit system/runtime/shell/diagnostics commands through apps/ui/src/lib/infrastructureCommandContracts.ts."
  }

  Write-Host "Infrastructure command client-path gate passed."
  exit 0
}

if ($InventoryDomainQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainQueryBypassPatterns `
    -PathRoots $domainQueryBypassRoots `
    -ExcludeRegexes $domainQueryBypassExcludeRegexes `
    -ExtraRgGlobs $domainQueryBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "domain_query_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct domain query client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Domain query client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceDomainQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $domainQueryBypassPatterns `
    -PathRoots $domainQueryBypassRoots `
    -ExcludeRegexes $domainQueryBypassExcludeRegexes `
    -ExtraRgGlobs $domainQueryBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct domain query client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Domain query client-path gate failed. Route explicit env/templates queries through apps/ui/src/lib/domainQueryContracts.ts."
  }

  Write-Host "Domain query client-path gate passed."
  exit 0
}

if ($InventoryInfrastructureQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $infrastructureQueryBypassPatterns `
    -PathRoots $infrastructureQueryBypassRoots `
    -ExcludeRegexes $infrastructureQueryBypassExcludeRegexes `
    -ExtraRgGlobs $infrastructureQueryBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "infrastructure_query_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct infrastructure query client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Infrastructure query client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceInfrastructureQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $infrastructureQueryBypassPatterns `
    -PathRoots $infrastructureQueryBypassRoots `
    -ExcludeRegexes $infrastructureQueryBypassExcludeRegexes `
    -ExtraRgGlobs $infrastructureQueryBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct infrastructure query client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Infrastructure query client-path gate failed. Route explicit system/runtime/diagnostics queries through apps/ui/src/lib/infrastructureQueryContracts.ts."
  }

  Write-Host "Infrastructure query client-path gate passed."
  exit 0
}

if ($InventoryLiveRuntimeHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $liveRuntimeHelperPatterns `
    -PathRoots $liveRuntimeHelperRoots `
    -ExcludeRegexes $liveRuntimeHelperExcludeRegexes `
    -ExtraRgGlobs $liveRuntimeHelperExcludeGlobs
  $reportLines = @()
  $reportLines += "live_runtime_helper_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Live runtime method strings still exist outside the dedicated helper."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Live runtime helper inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceLiveRuntimeHelperPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $liveRuntimeHelperPatterns `
    -PathRoots $liveRuntimeHelperRoots `
    -ExcludeRegexes $liveRuntimeHelperExcludeRegexes `
    -ExtraRgGlobs $liveRuntimeHelperExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Live runtime helper bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Live runtime helper gate failed. Route runtime pane lifecycle calls through apps/ui/src/lib/liveRuntimeContracts.ts."
  }

  Write-Host "Live runtime helper gate passed."
  exit 0
}

if ($InventoryWorkspaceDomainQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $workspaceDomainQueryBypassPatterns `
    -PathRoots $workspaceDomainQueryBypassRoots `
    -ExcludeRegexes $workspaceDomainQueryBypassExcludeRegexes `
    -ExtraRgGlobs $workspaceDomainQueryBypassExcludeGlobs
  $reportLines = @()
  $reportLines += "workspace_domain_query_client_bypass_inventory"
  $reportLines += "generated_at=$(Get-Date -Format o)"
  $reportLines += "match_count=$($inventoryMatches.Count)"
  if ($inventoryMatches.Count -gt 0) {
    $reportLines += ""
    $reportLines += "matches:"
    $reportLines += $inventoryMatches
    Write-Warning "Direct workspace-domain query client bypasses still exist in apps/ui/src."
  }
  else {
    $reportLines += ""
    $reportLines += "matches: none"
    Write-Host "Workspace-domain query client bypass inventory is clean."
  }

  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Set-Content -Path $ReportPath -Value $reportLines
    Write-Host "Inventory report written to $ReportPath"
  }
  else {
    $reportLines | Write-Host
  }
  exit 0
}

if ($EnforceWorkspaceDomainQueryClientPaths) {
  $inventoryMatches = Invoke-PatternSearchInPaths `
    -Patterns $workspaceDomainQueryBypassPatterns `
    -PathRoots $workspaceDomainQueryBypassRoots `
    -ExcludeRegexes $workspaceDomainQueryBypassExcludeRegexes `
    -ExtraRgGlobs $workspaceDomainQueryBypassExcludeGlobs
  if ($inventoryMatches.Count -gt 0) {
    Write-Host "Direct workspace-domain query client bypasses found:"
    Write-Host ($inventoryMatches -join [Environment]::NewLine)
    throw "Workspace-domain query client-path gate failed. Route workspace schema/view/run-detail queries through apps/ui/src/lib/workspaceQueryContracts.ts."
  }

  Write-Host "Workspace-domain query client-path gate passed."
  exit 0
}

$engineCefLeakPatterns = @(
  '#include\s+[<"]include/cef',
  '\bCefRefPtr\b',
  '\bCefBrowser\b',
  '\bCefClient\b',
  '\bCefApp\b',
  '\bcef_[A-Za-z0-9_]+\b'
)

$engineShellBoundaryPatterns = @(
  '#include\s+[<"]include/cef',
  '\bCefRefPtr\b',
  '\bCefBrowser\b',
  '\bCefClient\b',
  '\bCefApp\b',
  '\bcef_[A-Za-z0-9_]+\b',
  '#include\s+[<"]windows\.h[>"]',
  '#include\s+[<"]shells/'
)

if ($InventoryEngineCefLeakPaths) {
  $matches = @(Invoke-PatternSearchInPaths `
      -Patterns $engineCefLeakPatterns `
      -PathRoots @("engine") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  $reportLines = @("engine_cef_leak_inventory")
  if ($matches.Count -eq 0) {
    $reportLines += "none"
  } else {
    $reportLines += $matches
  }
  if ($ReportPath) {
    $parent = Split-Path -Parent $ReportPath
    if ($parent) {
      New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    $reportLines | Set-Content -Path $ReportPath
    Write-Host "Inventory report written to $ReportPath"
  } else {
    $reportLines | ForEach-Object { Write-Host $_ }
  }
  exit 0
}

if ($EnforceEngineCefLeakPaths) {
  $matches = @(Invoke-PatternSearchInPaths `
      -Patterns $engineCefLeakPatterns `
      -PathRoots @("engine") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  if ($matches.Count -gt 0) {
    Write-Host "Engine CEF leak violations found:"
    $matches | ForEach-Object { Write-Host $_ }
    exit 1
  }
  Write-Host "Engine CEF leak check passed."
  exit 0
}

if ($EnforcePathOwnershipRules) {
  $engineMatches = @(Invoke-PatternSearchInPaths `
      -Patterns $engineShellBoundaryPatterns `
      -PathRoots @("engine") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  if ($engineMatches.Count -gt 0) {
    Write-Host "Engine path ownership violations found:"
    $engineMatches | ForEach-Object { Write-Host $_ }
    exit 1
  }

  $retiredShellPaths = @(
    "src/app/cef",
    "src/app/win",
    "src/app/main.cc",
    "src/runner/main.cc",
    "src/bridge/devtools_client.cc",
    "src/bridge/devtools_client.h"
  )
  $existingRetired = @($retiredShellPaths | Where-Object { Test-Path $_ })
  if ($existingRetired.Count -gt 0) {
    Write-Host "Retired src shell paths found:"
    $existingRetired | ForEach-Object { Write-Host $_ }
    exit 1
  }

  $retiredSrcFiles = @(Get-PathFiles -PathRoots @("src") -ExcludeRegexes @('/\.gitkeep$'))
  if ($retiredSrcFiles.Count -gt 0) {
    Write-Host "Retired src ownership violations found:"
    $retiredSrcFiles | ForEach-Object {
      $relative = Resolve-Path -LiteralPath $_.FullName -Relative
      Write-Host $relative
    }
    exit 1
  }

  Write-Host "Path ownership rules check passed."
  exit 0
}

if ($EnforceCoreArchiveIndependence) {
  $matches = @(Invoke-PatternSearchInPaths `
      -Patterns @(
        '\bCefZipDirectory\b',
        '\bCefZipReader\b',
        '\bCefStreamReader\b'
      ) `
      -PathRoots @("engine", "tools/runner-core", "tools/runner-common") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  if ($matches.Count -gt 0) {
    Write-Host "Core archive independence violations found:"
    $matches | ForEach-Object { Write-Host $_ }
    exit 1
  }
  Write-Host "Core archive independence check passed."
  exit 0
}

if ($EnforceCoreRunnerCrossPlatformPaths) {
  $matches = @(Invoke-PatternSearchInPaths `
      -Patterns @(
        '#include\s+[<"]windows\.h[>"]'
      ) `
      -PathRoots @("tools/runner-core", "tools/runner-common") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  if ($matches.Count -gt 0) {
    Write-Host "Core runner cross-platform violations found:"
    $matches | ForEach-Object { Write-Host $_ }
    exit 1
  }
  Write-Host "Core runner cross-platform check passed."
  exit 0
}

if ($EnforceCrossPlatformDeleteSemantics) {
  $matches = @(Invoke-PatternSearchInPaths `
      -Patterns @(
        '\bprefer_recycle_bin\b',
        '\bSHFileOperationW\b',
        '\bFOF_ALLOWUNDO\b',
        'move path to recycle bin'
      ) `
      -PathRoots @("engine", "tools/runner-core", "tools/runner-common") `
      -ExtraRgGlobs @("!**/node_modules/**", "!**/out/**"))
  if ($matches.Count -gt 0) {
    Write-Host "Cross-platform delete semantic violations found:"
    $matches | ForEach-Object { Write-Host $_ }
    exit 1
  }
  Write-Host "Cross-platform delete semantic check passed."
  exit 0
}

if ($EnforceBuildGraphConsistency) {
  $cmakeText = Get-Content -Path "CMakeLists.txt" -Raw
  $presetText = Get-Content -Path "CMakePresets.json" -Raw
  $coreWorkflowText = Get-Content -Path ".github/workflows/core-headless.yml" -Raw
  $cefWorkflowText = Get-Content -Path ".github/workflows/e2e.yml" -Raw
  $requiredFragments = @(
    'option(AW_BUILD_CEF_SHELL',
    'option(AW_BUILD_HEADLESS_SHELL',
    'add_executable(IntegritellentRunnerCore',
    'if (AW_BUILD_CEF_SHELL AND AW_CEF_AVAILABLE)'
  )
  $missing = @()
  foreach ($fragment in $requiredFragments) {
    if (-not $cmakeText.Contains($fragment)) {
      $missing += $fragment
    }
  }
  if ($cmakeText.Contains('message(FATAL_ERROR "CEF not found')) {
    Write-Host "Build graph consistency check failed: unconditional CEF fatal remains in CMakeLists.txt"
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
  if ($cmakeText.Contains('add_executable(IntegritellentRunnerCore')) {
    foreach ($fragment in $forbiddenCoreFragments) {
      if ($cmakeText.Contains($fragment)) {
        Write-Host "Build graph consistency check failed: retired src path remains in CMakeLists.txt: $fragment"
        exit 1
      }
    }
  }
  if ($missing.Count -gt 0) {
    Write-Host "Build graph consistency check failed. Missing fragments:"
    $missing | ForEach-Object { Write-Host $_ }
    exit 1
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
  if ($presetText -match '"generator"\s*:\s*"Visual Studio') {
    Write-Host "Build graph consistency check failed: Visual Studio generator preset remains in CMakePresets.json"
    exit 1
  }
  if ($missingPresets.Count -gt 0) {
    Write-Host "Build graph consistency check failed. Missing preset fragments:"
    $missingPresets | ForEach-Object { Write-Host $_ }
    exit 1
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
    Write-Host "Build graph consistency check failed. Missing core workflow fragments:"
    $missingCoreWorkflow | ForEach-Object { Write-Host $_ }
    exit 1
  }
  $requiredCefWorkflowFragments = @(
    'vars.AW_ENABLE_CEF_E2E == ''true''',
    'out/build-cef',
    '-BuildCefShell'
  )
  $missingCefWorkflow = @()
  foreach ($fragment in $requiredCefWorkflowFragments) {
    if (-not $cefWorkflowText.Contains($fragment)) {
      $missingCefWorkflow += $fragment
    }
  }
  if ($missingCefWorkflow.Count -gt 0) {
    Write-Host "Build graph consistency check failed. Missing optional CEF workflow fragments:"
    $missingCefWorkflow | ForEach-Object { Write-Host $_ }
    exit 1
  }
  Write-Host "Build graph consistency check passed."
  exit 0
}

$matches = Invoke-PatternSearch -Patterns $gatePatterns
if ($matches.Count -gt 0) {
  Write-Host "Legacy API symbols found:"
  Write-Host ($matches -join [Environment]::NewLine)
  throw "Legacy IPC symbol gate failed. Remove old state.getWorkbenchState/tab.*/pane.* API calls."
}

Write-Host "Legacy API symbol gate passed."
