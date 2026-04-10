Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-RepoRoot {
    param(
        [Parameter(Mandatory)]
        [string]$ScriptDirectory
    )

    return (Resolve-Path -LiteralPath (Join-Path $ScriptDirectory '..')).Path
}

function Resolve-ToolCommand {
    param(
        [Parameter(Mandatory)]
        [string[]]$Names
    )

    foreach ($name in $Names) {
        $command = Get-Command -Name $name -ErrorAction SilentlyContinue
        if ($command) {
            return $command.Source
        }
    }

    throw "Required command not found: $($Names -join ', ')"
}

function Resolve-RepoPath {
    param(
        [Parameter(Mandatory)]
        [string]$RepoRoot,
        [Parameter(Mandatory)]
        [string]$Path
    )

    if ([System.IO.Path]::IsPathRooted($Path)) {
        return [System.IO.Path]::GetFullPath($Path)
    }

    return [System.IO.Path]::GetFullPath((Join-Path $RepoRoot $Path))
}

function Get-RepoRelativePath {
    param(
        [Parameter(Mandatory)]
        [string]$RepoRoot,
        [Parameter(Mandatory)]
        [string]$Path
    )

    $repoUri = [System.Uri]((Resolve-Path -LiteralPath $RepoRoot).Path.TrimEnd([System.IO.Path]::DirectorySeparatorChar) + [System.IO.Path]::DirectorySeparatorChar)
    $targetUri = [System.Uri]([System.IO.Path]::GetFullPath($Path))
    $relativeUri = $repoUri.MakeRelativeUri($targetUri)
    return [System.Uri]::UnescapeDataString($relativeUri.ToString()).Replace('/', [System.IO.Path]::DirectorySeparatorChar)
}

function Format-CommandText {
    param(
        [Parameter(Mandatory)]
        [string]$Executable,
        [string[]]$Arguments = @()
    )

    $parts = @($Executable)
    foreach ($argument in $Arguments) {
        if ($argument -match '[\s"]') {
            $parts += '"' + ($argument -replace '"', '\"') + '"'
        }
        else {
            $parts += $argument
        }
    }

    return $parts -join ' '
}

function Test-MsvcToolchainReady {
    if (-not $IsWindows) {
        return $true
    }

    return [bool](Get-Command -Name cl.exe -ErrorAction SilentlyContinue)
}

function Invoke-RepoCommand {
    param(
        [Parameter(Mandatory)]
        [string]$RepoRoot,
        [Parameter(Mandatory)]
        [string]$Executable,
        [string[]]$Arguments = @(),
        [switch]$BootstrapMsvc
    )

    $commandPath = Resolve-ToolCommand -Names @($Executable)
    $commandText = Format-CommandText -Executable $Executable -Arguments $Arguments
    Write-Host ">> $commandText"

    if ($BootstrapMsvc -and -not (Test-MsvcToolchainReady)) {
        & (Join-Path $RepoRoot 'scripts/windows_msvc_bootstrap.ps1') -Executable $commandPath -Arguments $Arguments -WorkingDirectory $RepoRoot
        return
    }

    Push-Location $RepoRoot
    try {
        & $commandPath @Arguments
        $exitCode = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }

    if ($null -eq $exitCode) {
        $exitCode = 0
    }

    if ($exitCode -ne 0) {
        exit $exitCode
    }
}
