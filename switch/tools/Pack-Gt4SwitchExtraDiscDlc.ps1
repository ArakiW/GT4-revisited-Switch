<#
.SYNOPSIS
    Package an optional Tourist Trophy (DLC3) or GT3 A-Spec / GT Concept (DLC4) disc image
    as a standalone, uninstallable Nintendo Switch AddOnContent DLC NSP for GT4 Revisited.

.DESCRIPTION
    - Base Application ID : 0100673400048000 (GT4 Revisited Switch)
    - DLC3 (Tourist Trophy): 0100673400049003 -> mounts at dlc3:/discs/04_Tourist_Trophy.<ext>
    - DLC4 (GT3 / Concept) : 0100673400049004 -> mounts at dlc4:/discs/05_GT3_ASpec.<ext>

    Both DLCs are 100% optional and can be installed or uninstalled independently at any time
    via DBI / Tinfoil / Awoo / Switch Data Management without affecting the base GT4 game or saves.
    If the raw DLC exceeds 3.85 GiB (FAT32 margin), it is automatically compressed with HOS 12.0+
    native NCA LZ4 via hacBrewPackLZ so every output NSP stays strictly under the 4 GiB FAT32 limit.
#>
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('TT', 'GT3')]
    [string]$Game,

    [Parameter(Mandatory = $true)]
    [string]$DiscImage,

    [string]$Out = '',
    [string]$ExtraModsDir = '',
    [switch]$ForceLz4,
    [string]$StageRoot = '',
    [string]$Keyset = '',
    [string]$LzPacker = ''
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $DiscImage -PathType Leaf)) {
    throw ("Disc image not found: {0}" -f $DiscImage)
}

$dlcPacker = Join-Path $PSScriptRoot 'Pack-Gt4SwitchDlc.ps1'
if ($StageRoot -eq '') {
    $StageRoot = Join-Path (Get-Location).Path 'extra-dlc-stage'
}

if ($LzPacker -eq '') {
    $cmd = Get-Command 'hacbrewpacklz.exe' -ErrorAction SilentlyContinue
    if (-not $cmd) { $cmd = Get-Command 'hacbrewpacklz' -ErrorAction SilentlyContinue }
    if ($cmd) { $LzPacker = $cmd.Source }
}

if ($Keyset -eq '') {
    $candidates = @()
    if ($env:SWITCH_PROD_KEYS) { $candidates += $env:SWITCH_PROD_KEYS }
    if ($env:USERPROFILE) { $candidates += (Join-Path $env:USERPROFILE '.switch\prod.keys') }
    $Keyset = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    if (-not $Keyset) { throw 'No prod.keys found; pass -Keyset <path> or set SWITCH_PROD_KEYS' }
}

$ext = [System.IO.Path]::GetExtension($DiscImage).ToLowerInvariant()
if ($ext -ne '.iso' -and $ext -ne '.chd') {
    throw ("Unsupported disc extension '{0}' (expected .iso or .chd)" -f $ext)
}

if ($Game -eq 'TT') {
    $titleId  = '0100673400049003'
    $discName = '04_Tourist_Trophy' + $ext
    if ($Out -eq '') { $Out = Join-Path (Get-Location).Path '04_GT4R_TouristTrophy_DLC3.nsp' }
} else {
    $titleId  = '0100673400049004'
    $discName = '05_GT3_ASpec' + $ext
    if ($Out -eq '') { $Out = Join-Path (Get-Location).Path '05_GT4R_GT3_ASpec_DLC4.nsp' }
}

$romfsDir = Join-Path $StageRoot ($Game + '_romfs')
$discsDir = Join-Path $romfsDir 'discs'
if (Test-Path -LiteralPath $romfsDir) { Remove-Item -LiteralPath $romfsDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $discsDir | Out-Null

# Use hardlink when on the same NTFS volume, otherwise copy cleanly (never symlink, so IVFC reads full data).
$destDisc = Join-Path $discsDir $discName
$sameVol = ([System.IO.Path]::GetPathRoot($DiscImage).ToUpperInvariant() -eq [System.IO.Path]::GetPathRoot($destDisc).ToUpperInvariant())
if ($sameVol) {
    cmd /c mklink /H "$destDisc" "$DiscImage" | Out-Null
    if ($LASTEXITCODE -ne 0) { Copy-Item -LiteralPath $DiscImage -Destination $destDisc -Force }
} else {
    Copy-Item -LiteralPath $DiscImage -Destination $destDisc -Force
}

if ($ExtraModsDir -ne '' -and (Test-Path -LiteralPath $ExtraModsDir -PathType Container)) {
    Copy-Item -LiteralPath $ExtraModsDir -Destination (Join-Path $romfsDir 'mods') -Recurse -Force
}

$rawBytes = (Get-Item -LiteralPath $destDisc).Length
$needLz4 = $ForceLz4.IsPresent -or ($rawBytes -gt 4100000000) # > ~3.82 GiB raw needs LZ4 for FAT32
$rawOut = if ($needLz4) { Join-Path $StageRoot ($Game + '_raw.nsp') } else { $Out }

# Strip HOME/USERPROFILE during packing so packers never touch ~/.switch/prod.keys
$savedHome = $env:HOME; $savedProfile = $env:USERPROFILE
$env:HOME = ''; $env:USERPROFILE = ''
try {
    & $dlcPacker -RomfsDir $romfsDir -Out $rawOut -TitleId $titleId -AppTitleId '0100673400048000' `
        -StageRoot (Join-Path $StageRoot ($Game + '_hbp')) -Keyset $Keyset

    if ($needLz4) {
        if (-not $lzPacker) { throw 'ISO exceeds 3.82 GiB FAT32 margin and hacbrewpacklz.exe was not found' }
        $lzOutDir = Join-Path $StageRoot ($Game + '_lz4_out')
        if (Test-Path -LiteralPath $lzOutDir) { Remove-Item -LiteralPath $lzOutDir -Recurse -Force }
        New-Item -ItemType Directory -Force -Path $lzOutDir | Out-Null
        Write-Host '=== Compressing DLC NSP with HOS 12.0+ native NCA LZ4 ==='
        & $lzPacker compress -k $Keyset --nspdir $lzOutDir --separatedlc $rawOut
        if ($LASTEXITCODE -ne 0) { throw ("hacbrewpacklz compress failed with exit {0}" -f $LASTEXITCODE) }
        $builtLz = Get-ChildItem -LiteralPath $lzOutDir -Filter '*.nsp' | Select-Object -First 1
        if (-not $builtLz) { throw 'hacbrewpacklz compress produced no NSP' }
        if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Force }
        Move-Item -LiteralPath $builtLz.FullName -Destination $Out
    }

    $finalSize = (Get-Item -LiteralPath $Out).Length
    if ($finalSize -gt 4294967295) {
        throw ("Output DLC NSP exceeds FAT32 4 GiB limit: {0:N0} bytes" -f $finalSize)
    }

    if ($lzPacker) {
        Write-Host '=== Verifying DLC NSP integrity (hash + crypto readback) ==='
        & $lzPacker verify -k $Keyset $Out
        if ($LASTEXITCODE -ne 0) { throw ("hacbrewpacklz verify failed with exit {0}" -f $LASTEXITCODE) }
    }
}
finally {
    $env:HOME = $savedHome; $env:USERPROFILE = $savedProfile
}

Write-Host ('DONE: {0} ({1:N0} bytes = {2:N2} GiB, TitleID={3}, LZ4={4})' -f $Out, $finalSize, ($finalSize / 1GB), $titleId, $needLz4)
