<#
.SYNOPSIS
    Build a release and install winq for the current user.

.DESCRIPTION
    - builds the release preset
    - copies winq.exe / winqc.exe to the prefix (default %LOCALAPPDATA%\Programs\winq)
    - gathers Qt DLLs and QML modules with windeployqt, plus the MSVC runtime DLLs
    - adds the prefix to the user PATH (skip with -NoPath)
    No administrator rights needed. Undo with scripts/uninstall.ps1.

.EXAMPLE
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/install.ps1
#>
[CmdletBinding()]
param(
    [string]$Prefix = "$env:LOCALAPPDATA\Programs\winq",
    [switch]$NoPath
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

& (Join-Path $PSScriptRoot 'build.ps1') -Preset release
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$build = Join-Path $repo 'build\release'

# Files of a running winq are locked.
$running = Get-Process winq -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Prefix, 'OrdinalIgnoreCase') }
if ($running) {
    throw "winq is running from $Prefix. Quit it first (winqc quit, or winqc -c <name> quit)."
}

New-Item -ItemType Directory -Force $Prefix | Out-Null
Copy-Item (Join-Path $build 'winq.exe'), (Join-Path $build 'winqc.exe'), (Join-Path $build 'winqcw.exe') $Prefix -Force

# Qt DLLs, plugins and the QML modules imported by the examples and scripts/deploy/imports.qml.
$windeployqt = Join-Path $env:WINQ_QT_DIR 'bin\windeployqt.exe'
& $windeployqt --release --no-translations --no-system-d3d-compiler --no-compiler-runtime `
    --qmldir (Join-Path $repo 'examples') --qmldir (Join-Path $PSScriptRoot 'deploy') `
    --dir $Prefix (Join-Path $Prefix 'winq.exe') | Out-Null
if ($LASTEXITCODE) { throw "windeployqt failed ($LASTEXITCODE)" }

# MSVC runtime DLLs next to the executables (app-local), so no redistributable install is needed
# (hence --no-compiler-runtime above: windeployqt would otherwise add the vc_redist installer).
$crt = Get-ChildItem (Join-Path $env:VCToolsRedistDir 'x64') -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
if ($crt) { Copy-Item (Join-Path $crt.FullName '*.dll') $Prefix -Force }

if (-not $NoPath) {
    $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
    $entries = @($userPath -split ';' | Where-Object { $_ })
    if ($entries -notcontains $Prefix) {
        [Environment]::SetEnvironmentVariable('Path', (($entries + $Prefix) -join ';'), 'User')
        Write-Host "Added $Prefix to the user PATH (open a new terminal to use it)."
    }
}

Write-Host "Installed winq to $Prefix"
