<#
.SYNOPSIS
    Package GT4 Revisited (Nintendo Switch) as an installable 3-NCA CFW NSP.

.DESCRIPTION
    Converts the built devkitA64 ELF (`gt4-switch\build\gt4r-switch\gt4r`) into an
    installable Nintendo Switch HOME Menu NSP (`gt4r.nsp`) containing:
      - Program NCA (ExeFS: `main` NSO with embedded non-deletable ArakiW boot splash
        + CFW `main.npdm` with SdCard permission 0x200000; RomFS: `about.txt`)
      - Control NCA (`control.nacp` with VideoCapture=Disable (0) + 256x256 GT4 icon)
      - Meta NCA (CNMT-digest-fixed metadata accepted by DBI / Tinfoil / Awoo / Citron)

    Note: Game discs (`gt4.iso`, `prologue.iso`), saves, and mods stay on the SD card
    at `sdmc:/switch/gt4r/` (identical path to `gt4r.nro`).
#>
param(
    [string]$Out = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\build\gt4r-switch\gt4r.nsp',
    [string]$ElfPath = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\build\gt4r-switch\gt4r',
    [string]$NspAssetDir = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\nsp',
    [string]$RomfsDir = '',
    [string]$StageRoot = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\build\nsp-stage',
    [string]$SdkRoot = 'E:\AI\Nintendo SDK 18.3(1).1\installed-sdk-18.3.1\NintendoSDK',
    [string]$Packer = 'D:\gt4-disc\GT4-revisited-switch\gt4-switch\tools\hacbrewpack-win\hacbrewpack.exe',
    [string]$Keyset = '',
    [string]$WslDistro = ''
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

$iconPath = Join-Path $NspAssetDir 'icon.bmp'
$nmetaSource = Join-Path $NspAssetDir 'gt4r.nmeta'
$npdmJson = Join-Path $NspAssetDir 'gt4r-cfw-npdm.json'
$romfsDir = if ($RomfsDir -ne '') { $RomfsDir } else { Join-Path $NspAssetDir 'romfs' }

$toolCandidates = @(
    'E:\AI\GT4\dkp\opt\devkitpro\tools\bin',
    'E:\AI\RealRacing3-switch\.tools\devkitPro\msys64\opt\devkitpro\tools\bin'
)
$elf2nso = $null
$npdmtool = $null
foreach ($dir in $toolCandidates) {
    if (-not $elf2nso -and (Test-Path -LiteralPath (Join-Path $dir 'elf2nso.exe'))) { $elf2nso = Join-Path $dir 'elf2nso.exe' }
    if (-not $npdmtool -and (Test-Path -LiteralPath (Join-Path $dir 'npdmtool.exe'))) { $npdmtool = Join-Path $dir 'npdmtool.exe' }
}
if (-not $elf2nso) { throw 'elf2nso.exe not found' }
if (-not $npdmtool) { throw 'npdmtool.exe not found' }

$authoringTool = Join-Path $SdkRoot 'Tools\CommandLineTools\AuthoringTool\AuthoringTool.exe'
$makeMeta = Join-Path $SdkRoot 'Tools\CommandLineTools\MakeMeta\MakeMeta.exe'
$desc = Join-Path $SdkRoot 'Resources\SpecFiles\Desc\NX-NXFP2-a64\Application.autogen.desc'

foreach ($req in @($ElfPath, $iconPath, $nmetaSource, $npdmJson, $authoringTool, $makeMeta, $desc, $Packer, $Keyset)) {
    if (-not (Test-Path -LiteralPath $req -PathType Leaf)) {
        throw ("Required input missing: {0}" -f $req)
    }
}
if (-not (Test-Path -LiteralPath $romfsDir -PathType Container)) {
    throw ("RomFS directory missing: {0}" -f $romfsDir)
}

$stage = $StageRoot
if (Test-Path -LiteralPath $stage) {
    Remove-Item -LiteralPath $stage -Recurse -Force
}
foreach ($d in @('meta', 'code', 'out', 'control', 'cfw')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $stage $d) | Out-Null
}

$metaStaged = Join-Path $stage 'meta\gt4r.nmeta'
$metaText = [System.IO.File]::ReadAllText($nmetaSource).Replace('@GT4_ICON_PATH@', $iconPath)
[System.IO.File]::WriteAllText($metaStaged, $metaText, (New-Object System.Text.UTF8Encoding($false)))

$env:NINTENDO_SDK_ROOT = $SdkRoot

Write-Host '=== Stage 1: Nintendo SDK metadata & control NCA generation ==='
& $authoringTool validatemeta --platform NX --meta $metaStaged --type Application
if ($LASTEXITCODE -ne 0) { throw 'validatemeta failed' }

$gcsPatcher = Join-Path $PSScriptRoot 'patch_armv9_unwind_gcs.py'
if (Test-Path -LiteralPath $gcsPatcher -PathType Leaf) {
    & python $gcsPatcher $ElfPath
    if ($LASTEXITCODE -ne 0) { throw 'patch_armv9_unwind_gcs.py failed' }
}

& $elf2nso $ElfPath (Join-Path $stage 'code\main')
if ($LASTEXITCODE -ne 0) { throw 'elf2nso failed' }

& $makeMeta --platform NX --meta $metaStaged --desc $desc -o (Join-Path $stage 'code\main.npdm')
if ($LASTEXITCODE -ne 0) { throw 'MakeMeta failed' }

$devNsp = Join-Path $stage 'out\gt4r-dev.nsp'
& $authoringTool creatensp --platform NX -o $devNsp --meta $metaStaged --type Application `
    --desc $desc --program (Join-Path $stage 'code') --ignore-nss-nrs-option
if ($LASTEXITCODE -ne 0) { throw 'creatensp failed' }

& $authoringTool checkintegrity --platform NX $devNsp
if ($LASTEXITCODE -ne 0) { throw 'dev NSP checkintegrity failed' }

& $authoringTool extract -o (Join-Path $stage 'control') `
    --targetregex 'control\.nacp|icon_AmericanEnglish\.dat' $devNsp | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'extracting control failed' }

$controlNacp = Get-ChildItem -LiteralPath (Join-Path $stage 'control') -Recurse -Filter 'control.nacp' | Select-Object -First 1
$controlIcon = Get-ChildItem -LiteralPath (Join-Path $stage 'control') -Recurse -Filter 'icon_AmericanEnglish.dat' | Select-Object -First 1
if (-not $controlNacp -or -not $controlIcon) { throw 'control.nacp or icon_AmericanEnglish.dat missing' }

Write-Host '=== Stage 2: CFW NPDM + hacbrewpack (CNMT-digest fork) ==='
$cfw = Join-Path $stage 'cfw'
foreach ($d in @('exefs', 'control', 'nsp', 'backup')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $cfw $d) | Out-Null
}
Copy-Item -LiteralPath (Join-Path $stage 'code\main') -Destination (Join-Path $cfw 'exefs\main')

$cfwNpdmPath = Join-Path $cfw 'exefs\main.npdm'
$prevPref = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
& $npdmtool $npdmJson $cfwNpdmPath 1>$null 2>$null
$npdmExit = $LASTEXITCODE
$ErrorActionPreference = $prevPref
if ($npdmExit -ne 0 -or -not (Test-Path -LiteralPath $cfwNpdmPath -PathType Leaf)) {
    throw ("npdmtool failed (exit {0})" -f $npdmExit)
}

# Verify NPDM header, Title ID, SdCard FAH permission (0x200000), and CodeMemory SVCs
$npdmBytes = [System.IO.File]::ReadAllBytes($cfwNpdmPath)
if ($npdmBytes.Length -lt 0x80 -or [System.Text.Encoding]::ASCII.GetString($npdmBytes, 0, 4) -ne 'META') {
    throw 'main.npdm missing META magic'
}
$mainStack = [System.BitConverter]::ToUInt32($npdmBytes, 0x1C)
if ($mainStack -lt 0x400000) {
    throw ("main.npdm MainThreadStackSize 0x{0:X} is smaller than required 0x400000 (4 MiB)" -f $mainStack)
}
$aciOff = [System.BitConverter]::ToUInt32($npdmBytes, 0x70)
$npdmTid = [System.BitConverter]::ToUInt64($npdmBytes, $aciOff + 0x10)
$tidMatch = [regex]::Match($metaText, '<ApplicationId>0x([0-9a-fA-F]+)</ApplicationId>')
$expectedTid = [Convert]::ToUInt64($tidMatch.Groups[1].Value, 16)
if ($npdmTid -ne $expectedTid) {
    throw ("Title ID mismatch: npdm=0x{0:X16} nmeta=0x{1:X16}" -f $npdmTid, $expectedTid)
}
$fahOff = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + 0x20)
$fahPerm = [System.BitConverter]::ToUInt64($npdmBytes, $aciOff + $fahOff + 4)
if (($fahPerm -band [uint64]0x200000) -eq 0) {
    throw ("main.npdm FAH permissions 0x{0:X16} missing SdCard bit 0x200000" -f $fahPerm)
}

# Parse NPDM SAC (Service Access Control) and verify critical SDL3/libnx services (psm, nvdrv, vi:u, fsp-srv, audren:u, hid)
$sacOff = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + 0x28)
$sacSz  = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + 0x2C)
$sacServices = [System.Collections.Generic.HashSet[string]]::new()
$pos = 0
while ($pos -lt $sacSz) {
    $ctrl = $npdmBytes[$aciOff + $sacOff + $pos]
    $slen = ($ctrl -band 0x07) + 1
    $pos += 1
    if ($pos + $slen -gt $sacSz) { break }
    $sname = [System.Text.Encoding]::ASCII.GetString($npdmBytes, $aciOff + $sacOff + $pos, $slen)
    [void]$sacServices.Add($sname)
    $pos += $slen
}
foreach ($reqSvc in @('aoc:u', 'apm', 'appletOE', 'audren:u', 'bsd:u', 'fsp-srv', 'hid', 'nvdrv', 'psm', 'set:sys', 'sfdnsres', 'time:u', 'vi:u')) {
    if (-not $sacServices.Contains($reqSvc)) {
        throw ("main.npdm SAC missing required Switch service: {0}" -f $reqSvc)
    }
}

# Parse NPDM KAC allowed SVC bitmask and verify EVERY svc #0xNN emitted in the ELF is allowed
$kacOff = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + 0x30)
$kacSz  = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + 0x34)
$allowedSvcs = [System.Collections.Generic.HashSet[int]]::new()
for ($k = 0; $k -lt $kacSz; $k += 4) {
    $word = [System.BitConverter]::ToUInt32($npdmBytes, $aciOff + $kacOff + $k)
    if (($word -band 0x1F) -eq 0x0F) {
        $grp = ([int]($word -shr 29)) -band 0x7
        $mask = ([uint32]($word -shr 5)) -band 0xFFFFFF
        for ($bit = 0; $bit -lt 24; $bit++) {
            if (($mask -band ([uint32]1 -shl $bit)) -ne 0) {
                [void]$allowedSvcs.Add(($grp * 24) + $bit)
            }
        }
    }
}
$objdump = $null
foreach ($od in @(
    'E:\AI\GT4\dkp\opt\devkitpro\devkitA64\bin\aarch64-none-elf-objdump.exe',
    'E:\AI\RealRacing3-switch\.tools\devkitPro\msys64\opt\devkitpro\devkitA64\bin\aarch64-none-elf-objdump.exe'
)) {
    if (Test-Path -LiteralPath $od -PathType Leaf) { $objdump = $od; break }
}
if ($objdump) {
    $disasm = & $objdump -d $ElfPath
    $usedSvcs = [System.Collections.Generic.HashSet[int]]::new()
    foreach ($line in $disasm) {
        if ($line -match '\bsvc\s+#0x([0-9a-fA-F]+)') {
            [void]$usedSvcs.Add([Convert]::ToInt32($Matches[1], 16))
        }
    }
    $forbidden = @()
    foreach ($s in ($usedSvcs | Sort-Object)) {
        if (-not $allowedSvcs.Contains($s)) { $forbidden += ('0x{0:x2}' -f $s) }
    }
    if ($forbidden.Count -gt 0) {
        throw ("ELF executes SVCs NOT permitted by main.npdm KAC (real Switch hardware would crash with InvalidSvc): {0}" -f ($forbidden -join ', '))
    }
    Write-Host ('Verified ELF SVCs ({0} unique) are 100% permitted by main.npdm KAC, and SAC includes psm + all required services.' -f $usedSvcs.Count)
}

Copy-Item -LiteralPath $controlNacp.FullName -Destination (Join-Path $cfw 'control\control.nacp')
Copy-Item -LiteralPath $controlIcon.FullName -Destination (Join-Path $cfw 'control\icon_AmericanEnglish.dat')

$nacpBytes = [System.IO.File]::ReadAllBytes((Join-Path $cfw 'control\control.nacp'))
if ($nacpBytes.Length -ne 0x4000 -or $nacpBytes[0x3035] -ne 0) {
    throw ("control.nacp check failed (len={0}, VideoCapture=0x{1:X2}, expected 0=Disable)" -f $nacpBytes.Length, $nacpBytes[0x3035])
}

function Convert-ToWslPath([string]$windowsPath) {
    $full = [System.IO.Path]::GetFullPath($windowsPath)
    return '/mnt/' + $full.Substring(0, 1).ToLower() + '/' + $full.Substring(3).Replace('\', '/')
}

$tidHex = '{0:x16}' -f $expectedTid
$isNativeExe = $Packer.ToLowerInvariant().EndsWith('.exe')
$packerExit = -1
if ($isNativeExe) {
    Write-Host ('Running native Windows 64-bit hacbrewpack on RomFS: {0}' -f $romfsDir)
    $prevPref2 = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $nativeArgs = @(
            '--keyset', $Keyset,
            '--keygeneration', '1',
            '--titleid', $tidHex,
            '--tempdir', (Join-Path $cfw 'temp'),
            '--ncadir', (Join-Path $cfw 'nca'),
            '--nspdir', (Join-Path $cfw 'nsp'),
            '--backupdir', (Join-Path $cfw 'backup'),
            '--exefsdir', (Join-Path $cfw 'exefs'),
            '--romfsdir', $romfsDir,
            '--controldir', (Join-Path $cfw 'control'),
            '--nosignncasig2', '--nopatchnacplogo', '--nologo', '--keepncadir'
        )
        Push-Location $cfw
        try {
            & $Packer @nativeArgs
            $packerExit = $LASTEXITCODE
        }
        finally {
            Pop-Location
        }
    }
    finally {
        $ErrorActionPreference = $prevPref2
    }
} else {
    $savedProxy = @{}
    foreach ($name in @('HTTP_PROXY', 'HTTPS_PROXY', 'ALL_PROXY', 'http_proxy', 'https_proxy', 'all_proxy')) {
        $savedProxy[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $null)
    }
    $stderrFile = Join-Path ([System.IO.Path]::GetTempPath()) ('gt4r-nsp-pack-{0}.err' -f [guid]::NewGuid().ToString('N'))
    try {
        $prevPref2 = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            $resolvedDistro = $WslDistro
            if ($resolvedDistro -eq '') {
                $candidates = [System.Collections.Generic.List[string]]::new()
                $candidates.Add('Ubuntu')
                $rawDistros = & wsl -l -q 2>$null
                if ($LASTEXITCODE -eq 0 -and $rawDistros) {
                    foreach ($line in $rawDistros) {
                        $clean = ($line -replace "`0", '').Trim()
                        if ($clean -and -not $candidates.Contains($clean)) { $candidates.Add($clean) }
                    }
                }
                foreach ($cand in $candidates) {
                    & wsl -d $cand --exec /bin/true 1>$null 2>$stderrFile
                    if ($LASTEXITCODE -eq 0) { $resolvedDistro = $cand; break }
                }
                if ($resolvedDistro -eq '') { throw 'No runnable WSL distro found' }
            }

            $argv = @(
                '-d', $resolvedDistro,
                '--cd', (Convert-ToWslPath $cfw),
                '--exec', (Convert-ToWslPath $Packer),
                '--keyset', (Convert-ToWslPath $Keyset),
                '--keygeneration', '1',
                '--titleid', $tidHex,
                '--tempdir', (Convert-ToWslPath (Join-Path $cfw 'temp')),
                '--ncadir', (Convert-ToWslPath (Join-Path $cfw 'nca')),
                '--nspdir', (Convert-ToWslPath (Join-Path $cfw 'nsp')),
                '--backupdir', (Convert-ToWslPath (Join-Path $cfw 'backup')),
                '--exefsdir', (Convert-ToWslPath (Join-Path $cfw 'exefs')),
                '--romfsdir', (Convert-ToWslPath $romfsDir),
                '--controldir', (Convert-ToWslPath (Join-Path $cfw 'control')),
                '--nosignncasig2', '--nopatchnacplogo', '--nologo', '--keepncadir'
            )
            & wsl @argv 1>$null 2>$stderrFile
            $packerExit = $LASTEXITCODE
        }
        finally {
            $ErrorActionPreference = $prevPref2
        }
    }
    finally {
        foreach ($name in $savedProxy.Keys) {
            [Environment]::SetEnvironmentVariable($name, $savedProxy[$name])
        }
        if (Test-Path -LiteralPath $stderrFile) {
            Remove-Item -LiteralPath $stderrFile -Force -ErrorAction SilentlyContinue
        }
    }
}
if ($packerExit -ne 0) { throw ("hacbrewpack failed with exit {0}" -f $packerExit) }

$patchedNacp = [System.IO.File]::ReadAllBytes((Join-Path $cfw 'control\control.nacp'))
$aocBaseId = [System.BitConverter]::ToUInt64($patchedNacp, 0x3070)
$aocRegType = $patchedNacp[0x3027]
$expectedAocBase = $expectedTid + [uint64]0x1000
if ($aocBaseId -ne $expectedAocBase) {
    throw ("control.nacp AddOnContentBaseId mismatch: got 0x{0:X16}, expected 0x{1:X16}" -f $aocBaseId, $expectedAocBase)
}
if ($aocRegType -ne 0) {
    throw ("control.nacp AddOnContentRegistrationType mismatch: got {0}, expected 0 (AllOnLaunch)" -f $aocRegType)
}
Write-Host ('Verified control.nacp AddOnContentBaseId = 0x{0:X16} (AddOnContentRegistrationType=0 AllOnLaunch)' -f $aocBaseId)

$built = Get-ChildItem -LiteralPath (Join-Path $cfw 'nsp') -Filter '*.nsp' | Select-Object -First 1
if (-not $built) { throw 'hacbrewpack produced no NSP' }

# Validate PFS0 container header (streaming read — supports > 2 GiB / > 4 GiB NSPs cleanly!)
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
if ($count -ne 3 -or $metaNcas.Count -ne 1) {
    throw ("Unexpected NSP structure (count={0}): {1}" -f $count, ($names -join ', '))
}

$outParent = Split-Path -Parent $Out
if (-not (Test-Path -LiteralPath $outParent)) { New-Item -ItemType Directory -Force -Path $outParent | Out-Null }
if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Force }
Move-Item -LiteralPath $built.FullName -Destination $Out

Write-Host ('SUCCESS: Built installable NSP -> {0} ({1:N0} bytes)' -f $Out, (Get-Item -LiteralPath $Out).Length)
for ($i = 0; $i -lt $count; $i++) {
    Write-Host ('  NCA[{0}]: {1} ({2:N0} bytes)' -f $i, $names[$i], $sizes[$i])
}
