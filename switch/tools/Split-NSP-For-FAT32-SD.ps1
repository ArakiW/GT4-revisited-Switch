<#
.SYNOPSIS
    Split a large Nintendo Switch NSP (> 4 GiB) into a FAT32-compatible split-NSP directory.
.DESCRIPTION
    Nintendo Switch FAT32 SD cards cannot store a single file larger than 4 GiB (4,294,967,295 bytes).
    - Method 1 (Recommended, no splitting needed):
      Connect Switch to PC via USB, open DBI -> "Run MTP responder", and drag the single .nsp file
      directly into "5: MicroSD Install". DBI / Horizon OS automatically splits installed NCAs on FAT32!
    - Method 2 (Offline FAT32 SD card reader, no USB cable):
      Run this script to split the .nsp into a folder named <filename>.nsp containing 00, 01, 02...
      (each chunk = 0xFFFF0000 = 4,294,901,760 bytes = 4 GiB - 64 KiB) and sets the FAT32 Archive
      attribute (+A) on the directory. Copy the entire <filename>.nsp folder onto your FAT32 SD card
      and install it with DBI / Tinfoil / Awoo / TinWoo / Goldleaf.
.EXAMPLE
    .\Split-NSP-For-FAT32-SD.ps1 -NspPath "GT4-Revisited-Switch-v0.2.1-AllInOne.nsp" -OutDir "F:\"
#>
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$NspPath,

    [Parameter(Mandatory = $false, Position = 1)]
    [string]$OutDir = ""
)

$ErrorActionPreference = 'Stop'

$src = Resolve-Path $NspPath
$srcInfo = Get-Item $src
if ($srcInfo.PSIsContainer) {
    throw "Input path is a directory, not an .nsp file: $src"
}

if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $srcInfo.DirectoryName "FAT32_Split_NSP"
}
$splitFolder = Join-Path $OutDir $srcInfo.Name
if (Test-Path $splitFolder) {
    Remove-Item -Recurse -Force $splitFolder
}
New-Item -ItemType Directory -Force -Path $splitFolder | Out-Null

# Standard Switch split-NSP chunk size: 0xFFFF0000 bytes (4 GiB - 64 KiB = 4,294,901,760 B)
# Safe on FAT32 (max 4,294,967,295 B) and aligned to 64 KiB clusters.
[int64]$chunkLimit = 0xFFFF0000L
$bufSize = 16 * 1024 * 1024
$buf = New-Object byte[] $bufSize

Write-Host "Source NSP : $($srcInfo.FullName) ($([Math]::Round($srcInfo.Length / 1GB, 2)) GB / $($srcInfo.Length) bytes)"
Write-Host "Target Dir : $splitFolder"

$inStream = [System.IO.File]::OpenRead($srcInfo.FullName)
try {
    $partIdx = 0
    [int64]$totalWritten = 0
    while ($totalWritten -lt $srcInfo.Length) {
        $partName = "{0:D2}" -f $partIdx
        $partPath = Join-Path $splitFolder $partName
        [int64]$partRemaining = [Math]::Min($chunkLimit, $srcInfo.Length - $totalWritten)
        Write-Host ("  Writing chunk {0} ({1:N0} bytes / {2:N2} GiB)..." -f $partName, $partRemaining, ($partRemaining / 1GB))

        $outStream = [System.IO.File]::Create($partPath)
        try {
            while ($partRemaining -gt 0) {
                $toRead = [int][Math]::Min([int64]$bufSize, $partRemaining)
                $got = $inStream.Read($buf, 0, $toRead)
                if ($got -le 0) {
                    throw "Unexpected EOF while reading source NSP."
                }
                $outStream.Write($buf, 0, $got)
                $partRemaining -= $got
                $totalWritten += $got
            }
        } finally {
            $outStream.Close()
        }
        $partIdx++
    }
} finally {
    $inStream.Close()
}

# Set the Windows Archive attribute (+A) on the split directory — required by Horizon OS / Atmosphere / DBI / Tinfoil
# to treat the folder as a single concatenated virtual file on FAT32 SD cards!
$dirInfo = Get-Item $splitFolder
$dirInfo.Attributes = $dirInfo.Attributes -bor [System.IO.FileAttributes]::Archive
# Also verify via attrib
& attrib +A $splitFolder | Out-Null

Write-Host ""
Write-Host "DONE! Created $partIdx FAT32-safe chunks in:"
Write-Host "  $splitFolder"
Write-Host "Directory attributes: $((Get-Item $splitFolder).Attributes)"
Get-ChildItem $splitFolder | Select-Object Name, Length | Format-Table -AutoSize
Write-Host "Next step: Copy the entire '$($srcInfo.Name)' folder onto your FAT32 Switch SD card and install it with DBI / Tinfoil / Awoo / TinWoo."
