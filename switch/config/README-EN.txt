================================================================
  GT4 Revisited v0.4.1 (Nintendo Switch Port - 60 FPS + Online)
  FAT32-Native Release: 1 Base + 4 Standard DLC NSPs (All < 4 GiB)
  Maintainer: ArakiW  GitHub: https://github.com/ArakiW/GT4-revisited-Switch
================================================================

[Package List (Every .nsp is standalone & strictly < 4 GiB for FAT32!)]
  1. 01_GT4R_v0.4.1_Base.nsp             (~3.39 GiB) [Required - Base Game v0.4.1-r6]
     Executable (v0.4.1-r6 / gt3r v0.11.1, Unified GT4/TT/GT3 host, Online, Vol30/31 60 FPS opts) + icon + 3 GT4 disc manifests + pool first half
  2. 02_GT4R_v0.2.1_DataPack_DLC1.nsp    (~3.40 GiB) [Required - GT4 DataPack DLC1]
     Second half of deduplicated pool (unchanged from v0.2.1/v0.2.2/v0.3.0/v0.4.1 — no redownload needed)
  3. 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp   (~1.60 GiB) [Optional - HD Tracks DLC2]
     15,763 Switch 60FPS HD track retextures (unchanged from v0.2.1/v0.2.2/v0.3.0/v0.4.1)
  4. 04_GT4R_TouristTrophy_DLC3.nsp      (~2.63 GiB) [Optional - Tourist Trophy DLC3]
     Tourist Trophy (Asia TC, with Online multiplayer support); optional & independently uninstallable!
  5. 05_GT4R_GT3_ASpec_DLC4.nsp          (~3.62 GiB) [Optional - GT3 A-Spec DLC4]
     Gran Turismo 3 A-Spec (seamless Unified Host launch from the same HOME icon); optional & independently uninstallable!

[Installation (Zero PC / Zero Splitting / Zero Archive-Bit Needed!)]
  1. Download directly on Switch, copy via phone, or copy onto a FAT32 SD
     card — every file is under 4 GiB and requires zero splitting or scripts.
  2. Install 01 + 02 (required) and any optional DLCs (03 HD Tracks / 04 Tourist
     Trophy / 05 GT3 A-Spec) in ANY order via DBI / Tinfoil / Awoo / TinWoo / Goldleaf.
     Any optional DLC can be installed or uninstalled independently without affecting the Base game.
  3. Only ONE "GT4 Revisited" icon appears on the Switch HOME Menu.
     * Launching 01 Base without 02 DLC1 displays a clear on-screen reminder.
     * Saves, config.ini, and logs live in sdmc:/switch/gt4r/ and survive updates.

----------------------------------------------------------------
[Built-in & Optional Discs (Instant In-Game Hot-Switch)]
  1. GT4 (China, Simplified Chinese - SCCS-60002) [01+02 Built-in]
  2. GT4 Spec II (SC/TC + PSP Cars MOD - SCUS-97436; US=TC / FR=SC) [01+02 Built-in]
  3. GT4 Prologue (CN Voice Driving Academy - SCAJ-20066) [01+02 Built-in]
  4. Tourist Trophy (Asia TC + Online Multiplayer) [Optional 04 DLC3]
  5. Gran Turismo 3 A-Spec (Unified Engine Host) [Optional 05 DLC4]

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
  6. Menu Aspect: Defaults to "16:9 Widescreen" (widescreen backdrops, native
     16:9 GT World Map & 3D car showrooms with centered unstretched 2D UI across
     all 3 discs); switch back anytime under Settings -> Display -> Menu aspect.

----------------------------------------------------------------
[Highlights in v0.4.1-switch-r6 (Latest)]
  - v0.4.1-r6 MAJOR — Tourist Trophy (DLC3 + Online), GT3 A-Spec (DLC4 Unified Host), Tegra X1 GPU/CPU/L1I Optimizations & SDL3 Audio Deadlock Fix:
    * Optional Standalone Game Disc DLCs (100% optional & independently uninstallable):
      - 04_GT4R_TouristTrophy_DLC3.nsp (Title ID 0100673400049003): full Tourist Trophy
        physics, rider posture, menus, and online multiplayer support via in-game hot-switch.
      - 05_GT4R_GT3_ASpec_DLC4.nsp (Title ID 0100673400049004): Gran Turismo 3 A-Spec
        launched seamlessly from the same HOME icon via the built-in Unified Engine Host.
    * Deep Switch Tegra X1 GPU / Mesa GLES & AArch64 Optimizations (verified 13+ min / 45,720 frames locked 60.0 FPS @ native 100% 720p, 2.2-3.0 ms CPU work on real Switch hardware):
      - Mesa/Nouveau channel tuning: narrow_waits=2 (0x369 ICache preserve), light_cache
        (armDCacheClean), 4x GPFIFO (2048->8192), KickoffPb retry, and nvGpuChannelGetErrorInfo fault forensics.
      - GLES 3.2 hot path: short_copies 256 KiB UBO ring + inline small uploads (96.5%+ fewer UBO orphans),
        skip_last_copy direct-to-FB0 GammaPass present (eliminating redundant full-screen blit), swap_copies O(1) swap.
      - Toolchain & hot-code packing: GCC 16.1 redline flags (-mearly-ra=none -mno-outline-atomics -fno-math-errno)
        across all TUs including libSDL3.a; custom order.ld packing the entire 60 Hz hot path from 30.2 MiB span down
        to 380 KiB contiguous right after .crt0 for Cortex-A57 L1I/iTLB locality; Horizon OS worker priority 0x30
        pinned to Cores 1 & 2 (keeping Core 0 clear for main loop, leaving Core 3 untouched for HOS); GT4R_SCISSOR_1X1=1 diagnostic.
    * Fixed Upstream SDL_switchaudio.c Audio Thread Deadlock: moved audrenWaitFrame() out of locked
      SWITCHAUDIO_PlayDevice into unlocked SWITCHAUDIO_WaitDevice and wait only while both double-buffers
      are busy (Free/Done exit), eliminating permanent audio/main-thread deadlocks during >21 ms load or sleep/wake stalls.
  - v0.4.1-r5 Hotfix — Fixed Switch 2P Controller Applet 1P Lockout & Single Horizontal Joy-Con Controls:
    * Root cause fixed: changed `enable_single_mode` from 1 to 0 in
      `switch_open_2p_controller_applet()` (Horizon OS treats `enable_single_mode=1`
      as 1-Player-only mode overriding `player_count_min/max = 2`), restoring the
      true 1P + 2P pairing screen (including SL+SR horizontal single Joy-Cons).
    * Fixed horizontal single Joy-Con analog stick rotation (-Y left / +Y right)
      and direct physical face/SL/SR button reads; added Player 1 / Player 2
      switcher, 2P pairing shortcut, and real Switch pad status to Controls UI.
    * Emulator 2P Tip (Citron / Eden / Ryujinx): switch to Docked mode and enable
      Player 2 ("Connect Controller") in Emulator Settings -> Controls.
  - v0.4.1-r4 NEW — Universal 60 FPS 2-Player Local Split-Screen across all 3 discs & Mods:
    * Added "2P Split-screen" directly below Quick Race on the Home Launcher,
      working on Retail GT4 CN, GT4 Spec II (+ PSP Cars MOD), GT4 Prologue, and
      external Mod tracks/cars. Dual-column setup screen supports course picker,
      laps, stacked/side-by-side layout, 0-4 AI opponents (up to 6 cars total) +
      difficulty, 1P/2P car/paint/AT-MT selection, and a built-in Switch 2P
      Controller Pairing Applet button.
    * Switch 60 FPS Split Boost (default ON on Switch; 1P mode 100% untouched):
      disables 3rd/4th mirror viewports, wet-road reflections, distant billboards,
      sun glare, course lamp glows & secondary cast shadows; shares env_cube
      between 1P/2P; tightens far clip/LOD; and lowers split-screen dynamic
      resolution floor to 55% (handheld starts at 70%). Switch ARM64 benchmarks:
      Tsukuba 2P -23% CPU / -24% GPU (5.2-5.8 ms), SS5 Night 2P + 4 AI (6 cars)
      -28% GPU (7.9-8.5 ms), Grand Canyon 2P 9.3-9.7 ms — locked 60 FPS!
    * Single Horizontal Joy-Con Ready: detach a pair of Joy-Cons and tap Pair 2P
      controllers for instant analog steering + button driving (South=Gas,
      East=Brake, West=Handbrake, North=View, SL/SR=Shift, +/-=Pause); dual
      Pro/wireless pads keep independent HD Rumble.
    * Native lightweight 2P Split HUD & 4-language Pause/Results fallback for
      GT4 Prologue (and Minimal HUD), waiting for both players to finish (or 15 s)
      before showing full-screen results.
  - v0.4.1-r3 Hotfix — Fixed immediate crash when opening the built-in Save Editor on retail GT4 / all ISOs:
    * Root cause fixed: guarded nullable `Row::cross_hint` before `std::string`
      construction in `screen_save_editor.cpp` (regression from v0.4.1-r1 4-language
      landscape UI pass that threw uncaught `std::logic_error` as soon as any save
      was opened), plus null-safe `std::localtime` checks, picker bounds guard,
      and 4-language garage count text. Verified full edit + add car + backup save
      on Switch ARM64 & PC with zero crashes.
  - v0.4.1-r2 Hotfix — Fixed severe GT Auto (Oil Change / Car Wash / Entrance) stutter:
    * Root cause fixed: pruned 20-40 unused car-body textures carried inside car
      shadow models and cached shadow GPU models with runtime DrawItem::alpha
      scaling so animated shadowOpacity / bottomShadow channels trigger zero GPU
      rebuilds or GL_TEXTURE_2D_ARRAY re-uploads (85.97 ms -> 5-10 ms, locked 60 FPS!).
    * Skinned character & motion curve optimization across GT Auto mechanics,
      pit crew (6 mechanics), license staff, and race drivers via in-place
      BoundSkin::pose_flat vertex buffer updates and O(log N) Mot1 binary search.
  - NEW — Native Nintendo Switch Online Battle & LAN Cross-Play:
    * Implemented libnx socketInitializeDefault() / nifm IPv4 & subnet directed
      broadcast support for Switch <-> Switch / PC / Android 6-car cross-play!
    * Works over the default public relay (gt3r.gameversions.com:47631), zero-
      server LAN auto-discovery / direct IP, or an optional self-hosted
      tools/gt3r-relay server; supports session codes and Protocol 8 lobby
      downloads for mod courses & axle wheels.
    * CFW Wi-Fi Safety Reminder: Always keep Atmosphere DNS MITM / Exosphere
      enabled on CFW Switches when connecting to Wi-Fi!
  - Merged upstream GT4 Revisited v0.4.1 (2be85efd) and gt3r v0.11.1 (91905059):
    * Redesigned landscape dual-column menus (Home launcher, Vehicle Catalog,
      Car/Course pickers, Saved Games, Settings sidebar — controller & touch);
    * Up to 32-car custom offline grids (Quick Race & Event Creator, with
      multi-page race results);
    * Direct in-race Pause SUSPEND save/resume, Frame Rate Target (30/60/Unlimited,
      Switch defaults to 60 fps), plus random race freeze, wheel motion blur &
      Spec II fixes.
  - Complete 4-language localization (EN / SC / TC / JA) across every new v0.4.1
    & gt3r v0.11.1 landscape UI screen; 100% of Switch 60 FPS CPU optimizations
    (audited 32-car safe) & Plan B 16:9 widescreen menus preserved.
  * Upgrading from v0.2.1 / v0.2.2 / v0.3.0: ONLY install the new
    01_GT4R_v0.4.1_Base.nsp! 02 DLC1 and 03 DLC2 are 100% compatible and
    unchanged; all saves and settings carry over automatically.

----------------------------------------------------------------
[Earlier Highlights (v0.3.0-switch-r1)]
  - All-course CPU optimization (measured on Switch Citron GLES3):
    * Grand Canyon Rally (grandcanyon) per-frame CPU work mean 27.62 -> 3.81 ms
      (-86.2%, 7.25x faster); scene animation sync anim.sync 22.15 -> 0.02 ms;
      draw calls grandcanyon 383 -> 191, paris_rally 601 -> 310, route5 590 -> 424,
      icerace 528 -> 173, assisi 458 -> 172, tsukuba 479 -> 224. Spectator- and
      photographer-heavy courses no longer stutter;
    * How: GPU vertex morphing for animated crowds + a separate layered-model path +
      per-view lazy animation building, Runway wall/triangle spatial indexes,
      allocation-free Session steps (parallel SimPool from 2 cars up), reused
      RaceSound buffers, audio thread pinned to Core 2 with deferred mixing on
      multi-step frames, 48 pre-linked GLES shader programs, staggered CLUT
      animation, and APM 460.8 MHz GPU boost;
    * After merging upstream, 9 courses were re-measured: draw-call and anim.sync
      counters are identical to the pre-merge build.
  - Merged upstream GT4 Revisited v0.3.0 (ecdaa204) and gt3r v0.10.0 (4afe5303):
    * Upstream's official Spec II / Online Test (SCUS_974.36) implementation replaces
      this fork's r5 hooks, with automatic Spec II detection kept for Switch .gt4d packs;
    * Reworked Online Battle lobby: CPU cars, car rules, tire limits, car setup,
      driving assists;
    * Mod liveries / wheels / events, vertical-cluster road collision, mouse
      steering, the Spec II notice screen, and more.
  - 308 new 4-language strings (English / 简体中文 / 繁體中文 / 日本語): every new
    v0.3.0 screen is fully translated.
  - The "Rumble strength" slider now really scales Switch 3D HD Rumble (0-200%);
    the 16:9 widescreen menus also cover upstream's new prize-car roulette.
  * Upgrading from v0.2.1 / v0.2.2 (any r-version): ONLY install the new
    01_GT4R_v0.3.0_Base.nsp! 02 DLC1 and 03 DLC2 are 100% compatible and unchanged;
    all saves and settings carry over automatically.

----------------------------------------------------------------
[Earlier Highlights (v0.2.2-switch-r3 and before)]
  - 16:9 Widescreen Menu Backdrops, World Map & True-16:9 3D Car Stages (r3):
    * Eliminates 4:3 black sidebars across GT4 Spec II, Retail GT4 CN, and GT4
      Prologue menus while keeping all 2D buttons, labels, logos, dialogs, and
      touch/pointer hitboxes 100% centered and unstretched.
    * True-16:9 3D showroom stages (Arcade, Dealership, Prize cars) with widened
      asymmetric camera frustums, reflections, and shadows — zero distortion.
    * Native 16:9 GT Mode World Map & Photo Travel Map showing real map scenery
      all the way to the widescreen edges.
    * Smart seamless backgrounds: looping background videos (Title Ford GT, Mode
      Selection, Course Categories, Track Previews) aspect-fill 16:9 edge-to-edge;
      checkerboard menus (Language Select, Options) auto-tile seamlessly; side
      panels (Maker Grid), gradients (Used Car), and hero photos (Dealership,
      Prologue) smoothly extend or softly feather into ambient wings.
    * Live 4-language toggle in Settings -> Display -> Menu aspect (16:9
      Widescreen default / 4:3 Classic).
  - Switch Camera Drift Fix + Latest Upstream v0.2.2 + 100% 4-Language UI (r2):
    * Fixed Switch race camera drifting/snapping right when steering slightly
      downward or using the right stick for throttle/brake: removed RY=pad.lefty
      and RX=pad.rightx from switch_race_bindings() and added automatic migration
      for existing sdmc:/switch/gt4r/config.ini files on boot.
    * Merged latest upstream GT4 Revisited v0.2.2 (8dc1a403) & gt3r (0f3e7432):
      Suspend & Resume mid-race (Pause -> Exit -> SUSPEND & EXIT, resume anytime
      from Hub or GT Mode map), driving motion blur, custom course weather,
      Settings -> About, custom camera Roof mount, mod wheel race/blur textures
      & rim highlight clamp, replay benchmark profiler, and async mod removal —
      preserving 100% of Switch Wave 16 60 FPS & Spec II features.
    * 100% 4-language (EN / SC / TC / JA) translation across ALL extra UI screens
      and shared gt3r UI (Save Editor, Quick Race, Car Picker, Car Database,
      Event Creator, Online Lobby, Replay Timeline, Video Export, Camera Editor,
      On-Screen Keyboard, File Browser, Model Viewer, Touch Editor, Suspended
      Races, and Settings) with expanded NotoSansCJK-Subset.otf (6,473 glyphs)
      and verified 0 missing UI glyphs.
  - Upgraded to upstream GT4 Revisited v0.2.2 (engine gt3r v0.9.7) + Switch Wave 16 (r1):
    * Tile-GPU rendering boosts on top of Wave 16: Switch defaults to quarter-res
      off-screen tire smoke (huge boost on Wet Tsukuba & Gion), 1-sample env cube
      with pre-placed transforms, opaque-texture no-discard Early-Z promotion,
      wet-road frustum skip, lighter menu car stage reflections, and async menu
      car/music/results loading (zero menu hitches).
    * Replay timeline scrubbing & speed control: press Minus (-) in a replay to
      pause, step frames (ZL/ZR), jump -10s/+5s (L/R), cycle speed 0.25x-4x (B),
      or drag on touch screen; press R3 to switch GT4 Photo Pause vs. Free Photo.
    * Clutch pedal & H-pattern shifter (Gears 1-7 & R) bindings for manual gearbox.
    * Pit stop overhead camera, touch buttons & full B-Spec pit view, wrong-way
      sign, Driving Missions 25-34 countdown, B-Spec latest lap readout, saved
      championship opponent/color preservation, all-hall Mod events (timed races
      & full entry limits), built-in Switch sdmc:/ file browser, safe top-down
      screen close, and crash flight recorder — all translated in 4 languages
      with 0 missing UI glyphs.
  - Exhaustive 3-Disc + Switch UI Zero-Missing-Glyph Audit & Fixes:
    * Built-in NotoSansCJK-Subset.otf last-resort rasterizer for KNJI fonts
      (22x22 native cell proportions with matching outlined/plain palettes),
      restoring glyphs absent from every disc .kf file (e.g. '萤' in Spec II
      SC '宽萤幕(16：9)') across all 3 discs and future mods.
    * Fixed < U+0300 symbols missing from Latin .fnt fonts (e.g. U+02C7 'ˇ' in
      Spec II TC) falling through to blank instead of checking the active .kf.
    * Fixed GT4 Prologue (SCAJ-20066) in-race HUD messages (28 TC / 22 JP
      strings like '自動駕駛中', '犯規減速 %d 秒') dropping all CJK characters,
      and enabled big5.kf + unicode.kf (8,473 glyphs) fallback merge in PrologueHud.
    * Per-fallback palette preservation in KanjiFont::merge_fallback, UTF-8-safe
      menu ellipsis truncation (abbreviate), and 100% (767/767) Switch UI glyph
      coverage (fixed TC '完整錶盤' -> '完整表盤').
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
  * Upgrading from v0.2.1 (r1 ~ r7) or v0.2.2 (r1 ~ r3): ONLY install the new
    01_GT4R_v0.3.0_Base.nsp! 02_GT4R_v0.2.1_DataPack_DLC1.nsp and
    03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp are 100% compatible and unchanged; all
    saves carry over automatically (legacy config.ini bindings auto-migrate)!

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
