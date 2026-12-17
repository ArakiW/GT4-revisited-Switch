================================================================
  GT4 Revisited v0.2.1 (Nintendo Switch Port - Locked 60 FPS)
  FAT32-Native Release: 1 Base + 2 Standard DLC NSPs (All < 4 GiB)
  Maintainer: ArakiW  GitHub: https://github.com/ArakiW/GT4-revisited-Switch
================================================================

[Package List (Every .nsp is standalone & strictly < 4 GiB for FAT32!)]
  1. 01_GT4R_v0.2.1_Base.nsp             (~3.38 GiB) [Required - Base Game]
     Executable + icon + 3 disc manifests + first half of deduplicated pool
  2. 02_GT4R_v0.2.1_DataPack_DLC1.nsp    (~3.40 GiB) [Required - DataPack DLC]
     Second half of deduplicated pool (unlocks all 3 built-in PS2 discs)
  3. 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp   (~1.60 GiB) [Optional - HD Tracks DLC]
     15,763 Switch 60FPS HD track retextures (replacements.gt4tpk)

[Installation (Zero PC / Zero Splitting / Zero Archive-Bit Needed!)]
  1. Download directly on Switch, copy via phone, or copy onto a FAT32 SD
     card — every file is under 4 GiB and requires zero splitting or scripts.
  2. Install all 3 .nsp files in ANY order via DBI / Tinfoil / Awoo / TinWoo /
     Goldleaf (03 DLC2 is optional; 01 + 02 alone gives you all 3 full discs).
  3. Only ONE "GT4 Revisited" icon appears on the Switch HOME Menu.
     * Launching 01 Base without 02 DLC1 displays a clear on-screen reminder.
     * Saves, config.ini, and logs live in sdmc:/switch/gt4r/ and survive updates.

----------------------------------------------------------------
[3 Built-in Discs (Instant In-Game Hot-Switch)]
  1. GT4 (China, Simplified Chinese - SCCS-60002)
  2. GT4 Spec II (SC/TC + PSP Cars MOD - SCUS-97436; US=TC / FR=SC)
  3. GT4 Prologue (CN Voice Driving Academy - SCAJ-20066)

----------------------------------------------------------------
[Switching Discs / Language / HD Mod In-Game]
  1. Press Minus (- / Select) on the title screen or GT Mode world map to
     open the GT4R Extra Menu.
  2. Language: Switch live between English / 简体中文 / 繁體中文 / 日本語.
  3. Discs: Open "Discs..." (or Settings -> Disc & saves) to hot-switch any
     built-in disc (extra .iso/.chd files in sdmc:/switch/gt4r/ also work).
  4. HD Track Pack: Toggle anytime under Settings -> Mods.
  5. Race HUD Style: Switch anytime under Settings -> Views & Replays -> Race
     HUD style between "Full gauges" (classic GT4 analog dials, now working on
     Spec II!) and "Minimal bar" (clean 1-line readout, applies live mid-race).

----------------------------------------------------------------
[Highlights in v0.2.1-switch-r4]
  - Fixed Spec II Open-Cockpit / F1 Driver & Pit-Crew Exploding Geometry:
    implemented SCUS_974.36's VU0-DMA (0xFD) packed skinning decoder (fixing
    Ferrari F2007, Formula GT, convertibles, classic racers & pit/GT Auto crews).
  - Spec II Full Classic Gauges + Live Race HUD Style Toggle: mapped all 9 HUD
    & dial tables for SCUS_974.36 (restoring analog speedo/tach/map/mirror on
    Spec II) and added a 4-language "Full gauges / Minimal bar" switch under
    Settings -> Views & Replays (applies live even from the pause menu).
  - Native Switch 3D Stereo HD Rumble: independent Left/Right dual-band LRA
    waveforms for kerbs, per-wheel bumps, off-road gravel/grass, tire scrub,
    13.5 Hz ABS pulse, wheelspin, gear-shift kick, rev-limiter & directional hits.
  - Seamless Wireless / 3rd-Party Controller Hot-Plug: supports Pro, 3rd-party
    BT/USB pads, GameCube Adapter, and MissionControl/sys-con PS5 DualSense /
    PS4 / Xbox pads with zero OS popup interruptions and rumble forwarding
    (Note: Sony DualSense adaptive trigger resistance is PC-only due to Horizon OS).
  - Fixed Spec II NAME ENTRY softlock on Switch and unified 2,836-glyph SC+TC
    race HUD font (zero missing Chinese glyphs in GT4 CN & Spec II B-Spec).
  * Upgrading from r1 / r2 / r3: only reinstall 01_GT4R_v0.2.1_Base.nsp — DLC1
    & DLC2 are 100% unchanged!

----------------------------------------------------------------
[Default Switch Controls]
  Left Stick / D-Pad : Steer
  Right Stick Up/Dn  : Analog Throttle / Brake (ZR / ZL also supported)
  A / X              : Shift Up / Shift Down
  B / Y              : Handbrake / Change View
  L / R              : Reverse / Nitrous (NOS)
  R3 (Right Click)   : Look Behind
  + (Plus)           : Pause
  - (Minus / Select) : GT4R Extra Menu (Discs / Save Editor / Mods)
================================================================
