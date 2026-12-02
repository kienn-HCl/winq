<#
.SYNOPSIS
    Configure, build and optionally run winq.

.EXAMPLE
    ./scripts/build.ps1                                    # debug build
    ./scripts/build.ps1 -Preset release
    ./scripts/build.ps1 -Run -- -p examples/hello          # build, then run with arguments

    From WSL:
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Run -- -p examples/hello
#>
[CmdletBinding()]
param(
    [ValidateSet('debug', 'release')]
    [string]$Preset = 'debug',
    [switch]$Run,
    [switch]$Clean,
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$RunArgs = @()
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

# Qt location: $env:WINQ_QT_DIR, defaulting to the usual install path.
if (-not $env:WINQ_QT_DIR) { $env:WINQ_QT_DIR = 'C:\Qt\6.12.1\msvc2022_64' }
if (-not (Test-Path "$env:WINQ_QT_DIR\lib\cmake\Qt6")) {
    throw "Qt not found at $env:WINQ_QT_DIR (set WINQ_QT_DIR)"
}

# Import the MSVC x64 environment once per session.
if (-not $env:VCToolsInstallDir) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'MSVC (VC.Tools.x86.x64) not found' }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    cmd /c "`"$vcvars`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] }
    }
}

$buildDir = Join-Path $repo "build\$Preset"
if ($Clean -and (Test-Path $buildDir)) { Remove-Item -Recurse -Force $buildDir }

if (-not (Test-Path (Join-Path $buildDir 'build.ninja'))) {
    cmake --preset $Preset
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
cmake --build --preset $Preset
if ($LASTEXITCODE) { exit $LASTEXITCODE }

if ($Run) {
    $env:PATH = "$env:WINQ_QT_DIR\bin;$env:PATH"
    & (Join-Path $buildDir 'winq.exe') @RunArgs
    exit $LASTEXITCODE
}
