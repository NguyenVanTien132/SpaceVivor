<#
.SYNOPSIS
    Resolve the installed MSVC environment and Windows SDK tools.

.DESCRIPTION
    Finds vcvars64.bat through vswhere, with a Visual Studio tree fallback,
    and selects the newest Windows SDK x64 bin directory that contains rc.exe.
    Callers can then run vcvars and add SdkBin to PATH in their cmd session.
#>
function Get-MsvcEnvironment {
    $programFilesX86 = ${env:ProgramFiles(x86)}
    $vcvars = $null

    if ($programFilesX86) {
        $vswhere = Join-Path $programFilesX86 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (Test-Path -LiteralPath $vswhere) {
            $install = & $vswhere -latest -products * `
                -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
                -property installationPath 2>$null
            if ($install) {
                $candidate = Join-Path $install 'VC\Auxiliary\Build\vcvars64.bat'
                if (Test-Path -LiteralPath $candidate) { $vcvars = $candidate }
            }
        }
    }

    if (-not $vcvars) {
        foreach ($base in @($programFilesX86, $env:ProgramFiles)) {
            if (-not $base) { continue }
            $visualStudioRoot = Join-Path $base 'Microsoft Visual Studio'
            if (-not (Test-Path -LiteralPath $visualStudioRoot)) { continue }
            $hit = Get-ChildItem -Path $visualStudioRoot `
                                 -Filter 'vcvars64.bat' -Recurse -ErrorAction SilentlyContinue |
                   Select-Object -First 1
            if ($hit) { $vcvars = $hit.FullName; break }
        }
    }

    if (-not $vcvars) {
        throw "vcvars64.bat not found. Install the Visual Studio C++ build tools (MSVC v143 or newer)."
    }

    $sdkBin = $null
    if ($programFilesX86) {
        $sdkRoot = Join-Path $programFilesX86 'Windows Kits\10\bin'
        if (Test-Path -LiteralPath $sdkRoot) {
            $sdkBin = Get-ChildItem -Path $sdkRoot -Directory -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                ForEach-Object { Join-Path $_.FullName 'x64' } |
                Where-Object { Test-Path -LiteralPath (Join-Path $_ 'rc.exe') } |
                Select-Object -First 1
        }
    }

    [pscustomobject]@{
        VcVars = $vcvars
        SdkBin = $sdkBin
    }
}
