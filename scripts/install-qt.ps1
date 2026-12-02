<#
.SYNOPSIS
    Download Qt (MSVC 64-bit) from the official Qt repository and unpack it, without the Qt
    installer or a Qt account.

.DESCRIPTION
    aqtinstall 3.3.0 cannot install Qt 6.12 (the repository layout changed), so this reads the
    repository's Updates.xml directly, downloads the needed archives, checks their SHA-1 and
    extracts them with the tar.exe that ships with Windows.

    Installs Qt base (qtbase, qtdeclarative, qtsvg, qttools, ...) plus qtshadertools and
    qtimageformats into <Destination>\<Version>\msvc2022_64. Does nothing if it is already there.

.EXAMPLE
    ./scripts/install-qt.ps1                       # Qt 6.12.1 into C:\Qt
    ./scripts/install-qt.ps1 -Destination D:\Qt
#>
[CmdletBinding()]
param(
    [string]$Version = '6.12.1',
    [string]$Destination = 'C:\Qt',
    [string[]]$Addons = @('qtshadertools', 'qtimageformats')
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest is very slow with the progress bar

$arch = 'msvc2022_64'
$target = Join-Path $Destination "$Version\$arch"
if (Test-Path (Join-Path $target 'lib\cmake\Qt6')) {
    Write-Host "Qt $Version already in $target"
    exit 0
}

$v = $Version -replace '\.', ''
$base = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_$v/qt6_${v}_$arch"
$work = Join-Path ([IO.Path]::GetTempPath()) "winq-qt-$v"
New-Item -ItemType Directory -Force $work, $target | Out-Null

Write-Host "Reading $base/Updates.xml"
[xml]$updates = (Invoke-WebRequest "$base/Updates.xml" -UseBasicParsing).Content

$wanted = @("qt.qt6.$v.win64_$arch") + ($Addons | ForEach-Object { "qt.qt6.$v.addons.$_.win64_$arch" })
foreach ($name in $wanted) {
    $package = $updates.Updates.PackageUpdate | Where-Object { $_.Name -eq $name }
    if (-not $package) { throw "package $name not found in Updates.xml" }
    $archives = $package.DownloadableArchives -split ',' | ForEach-Object { $_.Trim() } |
        Where-Object { $_ -and $_ -notlike 'qtdoc-*' }
    foreach ($archive in $archives) {
        $url = "$base/$name/$($package.Version)$archive"
        $file = Join-Path $work $archive
        Write-Host "  $archive"
        $expected = (New-Object Net.WebClient).DownloadString("$url.sha1").Trim().Substring(0, 40).ToLower()
        $ok = $false
        # Mirrors occasionally serve a broken file; try once more before giving up.
        foreach ($attempt in 1..2) {
            Invoke-WebRequest $url -OutFile $file -UseBasicParsing
            if ((Get-FileHash $file -Algorithm SHA1).Hash.ToLower() -eq $expected) { $ok = $true; break }
            Write-Host "    SHA-1 mismatch, retrying"
        }
        if (-not $ok) { throw "SHA-1 mismatch for $archive" }
        tar.exe -xf $file -C $target
        if ($LASTEXITCODE) { throw "extracting $archive failed" }
        Remove-Item $file
    }
}

Remove-Item -Recurse -Force $work
Write-Host "Installed Qt $Version to $target"
