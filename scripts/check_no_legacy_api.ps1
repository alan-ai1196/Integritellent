param(
  [switch]$EnforceDesktopWritePaths,
  [switch]$InventoryOnly,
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

  $rgArgs = @("-n", "-S")
  foreach ($pattern in $Patterns) {
    $rgArgs += @("-e", $pattern)
  }
  $rgArgs += $targets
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

$gatePatterns = @(
  '"state\.getWorkbenchState"',
  '"tab\.[A-Za-z]+"',
  '"pane\.[A-Za-z]+"',
  '"desktop\.createPaneSnapshot"',
  '"desktop\.listPaneSnapshots"',
  '"desktop\.restorePaneSnapshot"',
  '"plugin\.list"',
  '"plugin\.getSettings"',
  '"plugin\.setSettings"',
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
  '"agent\.subscribeEvents"'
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

$matches = Invoke-PatternSearch -Patterns $gatePatterns
if ($matches.Count -gt 0) {
  Write-Host "Legacy API symbols found:"
  Write-Host ($matches -join [Environment]::NewLine)
  throw "Legacy IPC symbol gate failed. Remove old state.getWorkbenchState/tab.*/pane.* API calls."
}

Write-Host "Legacy API symbol gate passed."
