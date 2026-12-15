GT4 Revisited — Nintendo Switch Native Port (60 FPS Release)
================================================================================
GitHub Repository & Releases: https://github.com/ArakiW/GT4-revisited-Switch

[1. TWO WAYS TO LAUNCH (NSP RECOMMENDED — r3 STABILITY HARDENING)]
Option A — Installable Switch HOME Menu NSP (Recommended):
  - Install `gt4r.nsp` using DBI / Tinfoil / Awoo Installer.
  - `r3` disables NSP VideoCapture (0), expands MainThreadStackSize to 4 MiB, and
    enlarges all Switch worker thread stacks to 1 MiB (replacing libnx's 128 KB
    default), giving full 3.28 GB application memory straight from the HOME Menu.
  - Game discs, saves, config, and texture packs share `sdmc:/switch/gt4r/`.
  - Note: Unsigned homebrew `.nsp` titles require Atmosphere with up-to-date
    sigpatches / `sys-patch`. If Horizon refuses unsigned titles, update
    sigpatches / `sys-patch` or launch `gt4r.nro` via full-memory Homebrew Menu.

Option B — Homebrew Menu NRO (DO NOT USE ALBUM / APPLET MODE!):
  - Copy the `switch/gt4r/` folder onto your SD card's `switch/` directory.
  - Hold R while launching any installed game to open full-memory Homebrew Menu,
    then launch `GT4 Revisited`.
  - Warning: Launching via Album / Applet Mode (`010000000000100D`) only gives
    ~350-442 MB RAM and can cause `2168-0001` crashes when selecting game modes.

[2. SD CARD LAYOUT (SINGLE FOLDER — FAT32 & EXFAT BOTH SUPPORTED!)]
As of v0.1.5-switch-r2, `gt4r` natively reads multi-part split ISOs transparently
at full speed with zero decompression overhead and no Archive-bit required!
Every file in the FAT32 layout is <= 3.00 GiB and works identically on FAT32 & exFAT:
  - Side-by-side split chunks: `gt4.iso.00` (3.00 GiB) + `gt4.iso.01` (2.34 GiB)
  - Split folder: `gt4.iso/00` + `01` (even without the Horizon Archive bit)
  - Single intact file: `gt4.iso` (exFAT), `prologue.iso` (1.87 GiB), or `.chd`

SD card layout:
    sdmc:/switch/gt4r/gt4r.nsp            Installable HOME Menu NSP
    sdmc:/switch/gt4r/gt4r.nro            Homebrew Menu NRO
    sdmc:/switch/gt4r/gt4r.nacp           Homebrew Menu metadata
    sdmc:/switch/gt4r/config.ini          Switch 60 FPS defaults + dual-disc quick list
    sdmc:/switch/gt4r/args.txt            Optional launch args (blank by default)
    sdmc:/switch/gt4r/gt4.iso.00 / .01    FAT32 split GT4 disc (or single gt4.iso on exFAT)
    sdmc:/switch/gt4r/prologue.iso        GT4 Prologue Chinese-Voice disc (1.87 GB, SCAJ-20066)
    sdmc:/switch/gt4r/mods/               (Optional) Switch 60 FPS HD track texture pack

[3. HOW TO HOT-SWITCH TO THE GT4 PROLOGUE CHINESE-VOICE TUTORIAL DISC]
GT4 Prologue (`prologue.iso` / SCAJ-20066) features 46 Driving Academy lessons with
full official Mandarin Chinese instructor voice narration!

Switch in 3 steps with zero restart (v0.1.5-r4 adds English / 简体中文 / 繁體中文 / 日本語
extra-menu language switching + automatic folder scanning for ANY .iso/.chd filename!):
  Step 1: On the GT4 Title Screen (or GT Mode World Map), press the `-` (Minus /
          Select) button on your controller (or tap `GT4R menu` in the bottom-left)
          to return to the GT4 REVISITED Home Menu.
          * Switch UI language anytime on the Hub (`Language`) or top of `Discs...`.
  Step 2: Scroll down to `Discs...` and press A to open `SETTINGS -> Disc & saves`.
          * Any `.iso`, `.chd`, or FAT32 split image placed in `sdmc:/switch/gt4r/`
            (under ANY filename, including Traditional Chinese GT4 Prologue) is
            auto-discovered automatically — press `Rescan disc folder` anytime!
  Step 3: Select `prologue.iso` (or your Prologue disc filename) and press A (`open`)
          to immediately launch GT4 Prologue!
  * To switch back to full GT4, press `-` on the Prologue title screen -> `Discs...`
    -> select `gt4.iso`. Your last disc is automatically remembered in `config.ini`.

[4. SAVE EDITOR & HD TEXTURE PACKS]
  - Save Editor: In the GT4 REVISITED Home Menu, open `Save editor` to modify Credits
    (up to 99,999,999 Cr.), add cars, or unlock licenses (keeps an automatic backup).
  - HD Texture Pack: Place a Switch-optimized track texture pack inside
    `sdmc:/switch/gt4r/mods/` and toggle it on/off under `Mods`.

[5. DEFAULT SWITCH CONTROLS (PRO CONTROLLER / DUAL JOY-CON)]
  - Steer: Left Stick (analog) / D-Pad
  - Gas / Brake: Right Stick Up / Down (analog), or ZR / ZL
  - Shift Up / Down: A / X
  - Handbrake / View: B / Y
  - Reverse / Nitrous: L / R
  - Look Behind: R3 (Right Stick Click)
  - Pause: +
  - Return to GT4R Hub (Title / World Map): - (Minus / Select)

[6. SWITCH 60 FPS PRESET (config.ini)]
Wave 16 Switch-tuned defaults hold 60 FPS across tracks including SSR5 Night:
    msaa = 1
    anisotropy = 2
    showroom_wheels = off
    dynamic_resolution = on
    wet_road_interval = 2
    env_cube_faces = 1
Performance logs are written to `sdmc:/switch/gt4r/gt4r.log`.
