<#
.SYNOPSIS
    Remove a winq installed by scripts/install.ps1: the files, the user PATH entry and the
    autostart entries (HKCU Run "winq-*"). Shell directories and state under
    %LOCALAPPDATA%\winq are kept.
#>
[CmdletBinding()]
param(
    [string]$Prefix = "$env:LOCALAPPDATA\Programs\winq"
)

$ErrorActionPreference = 'Stop'

if (Get-Process winq -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($Prefix, 'OrdinalIgnoreCase') }) {
    throw "winq is running from $Prefix. Quit it first (winqc quit)."
}

$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
(Get-ItemProperty $run).PSObject.Properties | Where-Object { $_.Name -like 'winq-*' } | ForEach-Object {
    Remove-ItemProperty $run -Name $_.Name
    Write-Host "Removed autostart entry $($_.Name)"
}

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
$entries = @($userPath -split ';' | Where-Object { $_ -and $_ -ne $Prefix })
[Environment]::SetEnvironmentVariable('Path', ($entries -join ';'), 'User')

if (Test-Path $Prefix) { Remove-Item -Recurse -Force $Prefix }
Write-Host "Removed $Prefix"
