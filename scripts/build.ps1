<#
.SYNOPSIS
    Configure, build and test SpaceVivor.

.DESCRIPTION
    Wraps the CMake workflow presets and handles three environment details that
    a plain "cmake --workflow" invocation gets wrong on Windows:

      1. vcvars64.bat must run in the SAME shell as CMake. Calling it from
         PowerShell (`& '...\vcvars64.bat'`) starts a child cmd.exe, so INCLUDE,
         LIB and PATH are discarded when it exits and the build then fails with
         "Cannot open include file: 'assert.h'".

      2. vcvars64.bat overwrites VCPKG_ROOT with the vcpkg stub shipped inside
         the Visual Studio Build Tools. That stub has no ports tree, so a fresh
         configure fails with "raylib does not exist". This script captures the
         real vcpkg root first and restores it afterwards.

      3. rc.exe (the MSVC resource compiler) lives in the Windows SDK, which
         vcvars does not always put on PATH.

.PARAMETER Preset
    Workflow preset to run: release (default), debug, asan, exe (single portable
    SpaceVivor.exe with embedded data/assets, copied to exe\), or demo (optimized
    SpaceVivor-Demo.exe with the dev-tool, run through Play-Demo.cmd).

.EXAMPLE
    .\scripts\build.ps1
    .\scripts\build.ps1 -Preset debug
    .\scripts\build.ps1 -Preset asan
#>
[CmdletBinding()]
param(
    [ValidateSet('release', 'debug', 'asan', 'exe', 'demo')]
    [string]$Preset = 'release',

    # Build only this CMake target (no tests), e.g. spacevivor_balance for fast balance iteration.
    [string]$Target = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot

# --- 1. Locate a usable vcpkg -------------------------------------------------
# A valid root has a ports/ tree. The Visual Studio bundled copy does not, which
# is why $env:VCPKG_ROOT alone is not trustworthy after vcvars runs.
function Find-VcpkgRoot {
    $candidates = @()
    if ($env:VCPKG_ROOT) { $candidates += $env:VCPKG_ROOT }
    $candidates += 'C:\vcpkg'
    $candidates += Join-Path $env:USERPROFILE 'vcpkg'

    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c 'ports'))) { return (Resolve-Path $c).Path }
    }
    return $null
}

$vcpkgRoot = Find-VcpkgRoot
if (-not $vcpkgRoot) {
    throw "No vcpkg installation with a ports/ tree found. Set VCPKG_ROOT to a cloned vcpkg (e.g. C:\vcpkg) or install one there."
}

# --- 2. Resolve MSVC and Windows SDK tools -----------------------------------
. (Join-Path $PSScriptRoot 'msvc_environment.ps1')
$msvcEnvironment = Get-MsvcEnvironment
$vcvars = $msvcEnvironment.VcVars
$sdkBin = $msvcEnvironment.SdkBin
if (-not $sdkBin) {
    Write-Warning "rc.exe not found under Windows Kits\10\bin. The build may fail at the resource-compile step."
}

# --- 4. Run the workflow in one cmd session ----------------------------------
Write-Host "vcpkg   : $vcpkgRoot"
Write-Host "vcvars  : $vcvars"
Write-Host "sdk bin : $sdkBin"
Write-Host "preset  : $Preset"
Write-Host ''

# NOTE: do not put the Visual Studio Installer directory on PATH here. vcvars64
# prints "'vswhere.exe' is not recognized" without it, but that warning is
# cosmetic — vcvars falls back to its own layout and configures a working
# toolchain. With vswhere reachable it resolves a different installation and
# CMake then reports "The CXX compiler identification is unknown".
$parts = @()
$parts += "call `"$vcvars`" >nul"
# VCPKG_ROOT is re-set AFTER vcvars because vcvars overwrites it.
$parts += "set `"VCPKG_ROOT=$vcpkgRoot`""
if ($sdkBin) { $parts += "set `"PATH=$sdkBin;%PATH%`"" }
$parts += "cd /d `"$repoRoot`""
if ($Target) {
    $parts += "cmake --preset $(switch ($Preset) { 'asan' { 'windows-msvc-asan' } 'exe' { 'windows-msvc-exe' } 'demo' { 'windows-msvc-demo' } default { 'windows-msvc' } })"
    $parts += "cmake --build --preset $Preset --target $Target"
} else {
    $parts += "cmake --workflow --preset $Preset"
}

# The steps are written to a temporary .cmd rather than passed as one string to
# `cmd /c`. PowerShell 5.1 rewrites embedded quotes when it hands a string to a
# native program, which silently broke the `set "PATH=..."` steps: vcvars
# appeared to run but never modified PATH, and CMake then reported
# "The CXX compiler identification is unknown".
$runner = Join-Path ([System.IO.Path]::GetTempPath()) ("spacevivor_build_{0}.cmd" -f [guid]::NewGuid().ToString('N'))
$script = @('@echo off') + $parts
Set-Content -Path $runner -Value $script -Encoding ascii

# cmake and the compilers write progress to stderr. Under 'Stop', PowerShell 5.1
# turns any native stderr line into a terminating NativeCommandError, so the
# build would abort on its first warning. Success is decided by the exit code.
$ErrorActionPreference = 'Continue'
try {
    & cmd.exe /c $runner
    $code = $LASTEXITCODE
}
finally {
    Remove-Item $runner -Force -ErrorAction SilentlyContinue
}
exit $code
