<#
.SYNOPSIS
    Package a GT4 Revisited Switch AddOnContent (DLC) NSP (< 4 GiB FAT32-native).

.DESCRIPTION
    Uses the local hacbrewpack-win (`--addon`) to build a standard-crypto (ticketless)
    Nintendo Switch AddOnContent (0x82) NSP containing:
      - PublicData NCA (content_type = 0x5, IVFC RomFS from -RomfsDir)
      - Meta NCA (AddOnContent_<TitleId>.cnmt linked to -AppTitleId)

    Every output NSP is verified to contain 2 NCAs (1 PublicData + 1 CNMT Meta) and
    fit strictly under the 4 GiB FAT32 single-file limit (4,294,967,295 bytes).
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$RomfsDir,
    [Parameter(Mandatory = $true)]
    [string]$Out,
    [Parameter(Mandatory = $true)]
    [string]$TitleId,
    [string]$AppTitleId = '0100673400048000',
    [string]$StageRoot = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\build\dlc-stage',
    [string]$Packer = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\tools\hacbrewpack-win\hacbrewpack.exe',
    [string]$Keyset = ''
)

$ErrorActionPreference = 'Stop'

if ($Keyset -eq '') {
    $candidates = @(
        'D:\gt4-disc\GT4-revisited-switch\gt4-switch\citron\user\keys\prod.keys',
        'E:\AI\FH1_SWITCH\tools\citron\user\keys\prod.keys',
        'E:\Eden-rr3\prod.keys'
    )
    $Keyset = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    if (-not $Keyset) {
        throw ('No prod.keys found; checked: {0}' -f ($candidates -join ', '))
    }
}

foreach ($req in @($Packer, $Keyset)) {
    if (-not (Test-Path -LiteralPath $req -PathType Leaf)) {
        throw ("Required file missing: {0}" -f $req)
    }
}
if (-not (Test-Path -LiteralPath $RomfsDir -PathType Container)) {
    throw ("RomFS directory missing: {0}" -f $RomfsDir)
}

if (Test-Path -LiteralPath $StageRoot) {
    Remove-Item -LiteralPath $StageRoot -Recurse -Force
}
foreach ($d in @('temp', 'nca', 'nsp', 'backup')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $StageRoot $d) | Out-Null
}

Write-Host ('=== Packing Switch AddOnContent DLC {0} (App={1}) ===' -f $TitleId, $AppTitleId)
Write-Host ('RomFS: {0}' -f $RomfsDir)

$prevPref = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    $argsList = @(
        '--addon',
        '--titleid', $TitleId,
        '--appid', $AppTitleId,
        '--keyset', $Keyset,
        '--keygeneration', '1',
        '--tempdir', (Join-Path $StageRoot 'temp'),
        '--ncadir', (Join-Path $StageRoot 'nca'),
        '--nspdir', (Join-Path $StageRoot 'nsp'),
        '--backupdir', (Join-Path $StageRoot 'backup'),
        '--romfsdir', $RomfsDir,
        '--keepncadir'
    )
    Push-Location $StageRoot
    try {
        & $Packer @argsList
        $packerExit = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
}
finally {
    $ErrorActionPreference = $prevPref
}

if ($packerExit -ne 0) {
    throw ("hacbrewpack --addon failed with exit {0}" -f $packerExit)
}

$built = Get-ChildItem -LiteralPath (Join-Path $StageRoot 'nsp') -Filter '*.nsp' | Select-Object -First 1
if (-not $built) { throw 'hacbrewpack --addon produced no NSP' }

$hdrBuf = New-Object byte[] 4096
$fsIn = [System.IO.File]::OpenRead($built.FullName)
try {
    $hdrRead = $fsIn.Read($hdrBuf, 0, $hdrBuf.Length)
}
finally {
    $fsIn.Dispose()
}
if ($hdrRead -lt 0x40 -or [System.Text.Encoding]::ASCII.GetString($hdrBuf, 0, 4) -ne 'PFS0') {
    throw 'Output is not a valid PFS0 container'
}
$count = [System.BitConverter]::ToUInt32($hdrBuf, 4)
$table = 0x10
$stringBase = $table + ($count * 0x18)
$names = @()
$sizes = @()
for ($i = 0; $i -lt $count; $i++) {
    $base = $table + ($i * 0x18)
    $strOff = [System.BitConverter]::ToUInt32($hdrBuf, $base + 0x10)
    $end = $stringBase + [int]$strOff
    while ($end -lt $hdrRead -and $hdrBuf[$end] -ne 0) { $end++ }
    $names += [System.Text.Encoding]::UTF8.GetString($hdrBuf, $stringBase + [int]$strOff, $end - ($stringBase + [int]$strOff))
    $sizes += [long][System.BitConverter]::ToUInt64($hdrBuf, $base + 0x08)
}
$metaNcas = @($names | Where-Object { $_ -like '*.cnmt.nca' })
if ($count -ne 2 -or $metaNcas.Count -ne 1) {
    throw ("Unexpected DLC NSP structure (count={0}): {1}" -f $count, ($names -join ', '))
}

$outParent = Split-Path -Parent $Out
if (-not (Test-Path -LiteralPath $outParent)) { New-Item -ItemType Directory -Force -Path $outParent | Out-Null }
if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Force }
Move-Item -LiteralPath $built.FullName -Destination $Out

$finalSize = (Get-Item -LiteralPath $Out).Length
if ($finalSize -gt 4294967295) {
    throw ("Output DLC NSP exceeds FAT32 4 GiB limit: {0:N0} bytes" -f $finalSize)
}

Write-Host ('SUCCESS: Built Switch DLC NSP -> {0} ({1:N0} bytes = {2:N2} GiB)' -f $Out, $finalSize, ($finalSize / 1GB))
for ($i = 0; $i -lt $count; $i++) {
    Write-Host ('  NCA[{0}]: {1} ({2:N0} bytes)' -f $i, $names[$i], $sizes[$i])
}
