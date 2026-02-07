$ErrorActionPreference = "Stop"

$patterns = @(
  '"state\.getWorkbenchState"',
  '"tab\.[A-Za-z]+"',
  '"pane\.[A-Za-z]+"'
)

$targets = @("apps", "src", "scripts", ".github")

$rgArgs = @("-n", "-S")
foreach ($pattern in $patterns) {
  $rgArgs += @("-e", $pattern)
}
$rgArgs += $targets
$rgArgs += @("--glob", "!apps/ui/dist/**")
$rgArgs += @("--glob", "!out/**")
$rgArgs += @("--glob", "!docs/**")
$rgArgs += @("--glob", "!.git/**")

$matches = & rg @rgArgs
$exit = $LASTEXITCODE

if ($exit -eq 0) {
  Write-Host "Legacy API symbols found:"
  Write-Host $matches
  throw "Legacy IPC symbol gate failed. Remove old state.getWorkbenchState/tab.*/pane.* API calls."
}

if ($exit -gt 1) {
  throw "rg execution failed with exit code $exit"
}

Write-Host "Legacy API symbol gate passed."
