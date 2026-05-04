param(
    [switch]$ExportGitHubEnv,
    [string]$Executable = "",
    [string[]]$Arguments = @(),
    [string]$WorkingDirectory = ""
)

$ErrorActionPreference = "Stop"

function Resolve-VsDevCmd {
    $programFilesX86 = [System.Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
    if (-not $programFilesX86) {
        $programFilesX86 = [System.Environment]::GetEnvironmentVariable("ProgramFiles")
    }

    $vswhere = Join-Path $programFilesX86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "vswhere not found. Install Visual Studio Build Tools or Visual Studio."
    }

    $vsInstall = & $vswhere -latest -products * -property installationPath 2>$null
    if (-not $vsInstall) {
        throw "Visual Studio installation not found."
    }

    $devCmd = Join-Path $vsInstall "Common7\Tools\VsDevCmd.bat"
    if (-not (Test-Path $devCmd)) {
        throw "VsDevCmd.bat not found: $devCmd"
    }

    return $devCmd
}

function Import-MsvcEnvironment {
    if (-not $IsWindows) {
        return
    }

    if (Test-Path Env:VCINSTALLDIR) {
        return
    }

    $devCmd = Resolve-VsDevCmd
    $setOutput = & cmd.exe /d /s /c "`"$devCmd`" -arch=x64 -host_arch=x64 >nul && set"
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to import MSVC environment from $devCmd"
    }

    foreach ($line in $setOutput) {
        $parts = $line -split "=", 2
        if ($parts.Length -eq 2) {
            Set-Item -Path ("Env:" + $parts[0]) -Value $parts[1]
        }
    }
}

function Export-EnvironmentToGitHub {
    param([string]$Destination)

    if (-not $Destination) {
        throw "GITHUB_ENV path is not available."
    }

    $allowedNames = @(
        'PATH',
        'INCLUDE',
        'LIB',
        'LIBPATH',
        'VCINSTALLDIR',
        'VCToolsInstallDir',
        'VCToolsVersion',
        'VSINSTALLDIR',
        'VisualStudioVersion',
        'DevEnvDir',
        'ExtensionSdkDir',
        'FrameworkDir',
        'FrameworkVersion',
        'FrameworkDIR64',
        'FrameworkVersion64',
        'UniversalCRTSdkDir',
        'UCRTVersion',
        'WindowsSdkDir',
        'WindowsSDKVersion',
        'WindowsSDKLibVersion',
        'WindowsSDKBinPath',
        'WindowsLibPath',
        'Platform',
        'PlatformToolset'
    )

    $allowedPrefixes = @(
        'VSCMD_'
    )

    foreach ($entry in Get-ChildItem Env: | Sort-Object Name) {
        $name = $entry.Name
        $isAllowed = $allowedNames -contains $name
        if (-not $isAllowed) {
            foreach ($prefix in $allowedPrefixes) {
                if ($name.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
                    $isAllowed = $true
                    break
                }
            }
        }

        if (-not $isAllowed) {
            continue
        }

        $delimiter = "EOF_" + [System.Guid]::NewGuid().ToString("N")
        Add-Content -Path $Destination -Value ("{0}<<{1}" -f $name, $delimiter)
        Add-Content -Path $Destination -Value $entry.Value
        Add-Content -Path $Destination -Value $delimiter
    }
}

Import-MsvcEnvironment

if ($ExportGitHubEnv) {
    $githubEnv = [System.Environment]::GetEnvironmentVariable("GITHUB_ENV")
    Export-EnvironmentToGitHub -Destination $githubEnv
}

if ($Executable) {
    if ($WorkingDirectory) {
        Push-Location $WorkingDirectory
    }

    try {
        & $Executable @Arguments
        $commandExitCode = $LASTEXITCODE
        if ($commandExitCode -ne 0) {
            $joinedArgs = $Arguments -join ' '
            throw ("Command failed with exit code " + $commandExitCode + ". Command: " + $Executable + " " + $joinedArgs)
        }
    }
    finally {
        if ($WorkingDirectory) {
            Pop-Location
        }
    }
}
