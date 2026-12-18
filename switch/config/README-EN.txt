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
[Highlights in v0.2.1-switch-r6]
  - Fixed 4 real-hardware Switch issues (r6):
    * Spec II (PSP Cars MOD) car names, buying, & BuyCarDialog button clipping:
      fixed Adhoc VM LIST_ASSIGN scalar unpacking (purchasing now works for all
      new, used, and PSP cars!), added SpecDb language fallback so Spec II SC (FR)
      shows all car names & paints, and implemented GT4 Online packing rules so
      Cancel / Buy buttons are completely unclipped.
    * Switch 3D HD Rumble tuning for digital button throttle/brake: removed the
      constant throttle/brake baseline buzz so smooth straight asphalt stays silent,
      keeping stereo kerbs, gravel, real bumps, slides, ABS, heavy wheelspin, shift
      kicks, rev-limiter taps, and directional crashes crisp and distinct.
    * Complete per-glyph CJK font fallback chain (cn_menu -> cn_race -> tw_menu ->
      tw_race -> unicode -> big5) across menus, Race HUD, and extra UI — 0 missing
      glyphs in retail GT4 CN (all 261 previously missing characters restored!).
    * Switch sleep/wake sharpness & HD texture resilience: restores 100% render
      scale on wake with a 5s settle grace (75% Switch floor), automatically reopens
      stale replacements.gt4tpk handles, and verifies/remounts dlc1:/ & dlc2:/.
  - Complete Native C++ Implementation of ALL GT4 Spec II Features & SCUS_974.36 (r5):
    * All 6 Spec II Cameras & Physics Tweaks: Bonnet (6), Spec II Roof (7),
      Interior/Cockpit (18), Raised Chase (20), GT3 Loose Chase spring physics,
      and Spec II's camera pitch/nod-disable patch.
    * Spec II Settings & Save Persistence: Options -> Spec II Settings works end-
      to-end (Race Gauge Mode Default/Always Analog/Always Digital, camera toggles,
      randomizers, global ASM/TCS) and saves entrance_addr to gt4r-options.txt +
      the real PS2 save offset 0x39C6C (cross-compatible with PCSX2 saves).
    * Overhauled Exhaust Audio & Transmission Whine: loads carsound/exh0..3/{id},
      supports 4-level Transmission Volume (Off/Low/Med/High), and parses
      SCUS_974.36 gains, afterfire, mics, and 64-byte sound params tables.
    * Gameplay, Physics & Dive Replay: Lap Override (overrideLaps), Multi-Category
      AI (toggleMultiCategoryAI), Linear Trigger Sensitivity, Performance Index
      (getPerformanceIndex), SCUS_974.36 physics table (no corner throttle-hold),
      and SCUS_974.36 Dive Replay camera tables.
    * Full-Library Zero-Defect Model Audit: verified all 4,867 Spec II files /
      914 cars / 911 posed drivers (incl. 350Z Roadster & F2007) + 4,477 GT4 CN
      files with 0 issues.
  - Spec II Open-Cockpit / F1 Driver & Pit-Crew Skinning Fix (VU0-DMA 0xFD).
  - Spec II Full Classic Gauges + Live "Full gauges / Minimal bar" HUD toggle.
  - Native Switch 3D Stereo HD Rumble + seamless Pro / BT / GameCube / PS5
    DualSense / PS4 / Xbox hot-plug via MissionControl / sys-con.
  - Fixed Spec II NAME ENTRY softlock and unified 2,836-glyph SC+TC race font.
  * Upgrading from r1 ~ r5: only reinstall 01_GT4R_v0.2.1_Base.nsp —
    DLC1 & DLC2 are 100% unchanged!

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
