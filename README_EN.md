# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

[简体中文](README.md) | **English** | [Upstream README](README_UPSTREAM.md)

A native **Nintendo Switch** port and deep **60 FPS** optimization of **GT4 Revisited `v0.4.1`** (engine `gt3r v0.11.1`), featuring native **Switch Online Battle & LAN Cross-Play (Switch ↔ Switch / PC / Android)**, **up to 32-car custom offline grids**, redesigned **landscape dual-column menus**, Wave 16 Tegra X1 / Mesa OpenGL ES 3.2 + all-course CPU optimizations, native **GT4 Spec II (SC/TC + PSP Cars MOD)** support, **FAT32-native 3×NSP packaging (1 Base + 2 official Horizon OS AddOnContent DLCs, every file strictly `< 4 GiB` — zero PC, zero splitting, zero Archive bit)**, 4-language extra menus (**English / 简体中文 / 繁體中文 / 日本語**), and a built-in **Save Editor**.

> **Legal Disclaimer**: This repository and its GitHub Releases contain **only the open-source engine port, Nintendo Switch optimization layer, disc-repack tooling (`gt4tool repack-discs` / `pack-texmod`), AddOnContent DLC build scripts, and game-asset-free executable builds (`gt4r.nsp` / `gt4r.nro`)**. **No PlayStation 2 disc images (`.iso` / `.chd` / `.gt4d`), texture packs, Sony/Polyphony Digital copyrighted assets, console keys, or proprietary SDK binaries are included or distributed.** Supply your own legally dumped game discs. See [README_UPSTREAM.md](README_UPSTREAM.md) for upstream project details.

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![Version](https://img.shields.io/badge/upstream-v0.4.1%20(gt3r%200.11.1)-blue)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Online](https://img.shields.io/badge/online-Switch%20LAN%20%26%20Cross--Play-teal)
![FAT32](https://img.shields.io/badge/FAT32-Native%203xNSP%20%3C4GiB-blueviolet)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## Core Upgrades in `v0.4.1-switch-r3`

| Feature | Status & Details |
|---|---|
| **★ HOTFIX: Fixed Save Editor Immediate Crash on Retail GT4 / All ISOs (`v0.4.1-switch-r3`, Latest)** | ✅ Fixed a null-pointer regression introduced during the `v0.4.1-switch-r1` 4-language landscape UI refactor in `screen_save_editor.cpp`, where nullable `Row::cross_hint` (`nullptr`) was passed directly to `std::string`, throwing an uncaught `std::logic_error` immediately upon opening any save. Also added null-safe `std::localtime` checks, picker index bounds protection, and 4-language garage count localization. Verified end-to-end (open, all 8 tabs, edit credits, add car, backup & save) on both Switch ARM64 (`gt4r.nro`) and PC. |
| **★ HOTFIX: Fixed Severe GT Auto (Oil Change / Car Wash) Stutter & Skinned Character Optimization (`v0.4.1-switch-r2`)** | ✅ Pruned 20–40 unused car-body textures from car shadow models and switched animated `shadowOpacity` / `bottomShadow` to runtime `DrawItem::alpha` scaling (0 GPU rebuilds, 0 `GL_TEXTURE_2D_ARRAY` re-uploads), paired with in-place `BoundSkin::pose_flat()` vertex updates and $O(\log N)$ `Mot1` binary search across GT Auto mechanics, pit crews, license staff, and drivers. Switch GT Auto / Oil Change frame time dropped from **85.97 ms down to 5–10 ms (~9× faster)**, locked 60 FPS! |
| **★ Upstream `GT4 Revisited v0.4.1` + `gt3r v0.11.1` Merged · Native Switch Online Battle & LAN Cross-Play · 32-Car Custom Grids · Landscape Dual-Column Menus (`v0.4.1-switch-r1`)** | ✅ Major upstream feature release with **first-ever Nintendo Switch Online Battle & LAN multiplayer**, while preserving 100% of our Switch 60 FPS CPU optimizations (audited 32-car safe), Plan B 16:9 widescreen menus, `.gt4d` 3-disc packaging, DLC1/DLC2, 3D HD Rumble, and 0-missing-glyph 4-language UI:<br>• **NEW — Native Nintendo Switch Online Battle & LAN Cross-Play**: Implemented libnx `socketInitializeDefault()` / `nifm` IPv4 & subnet directed broadcast networking in `engine/gt3r`, enabling **Switch ↔ Switch / PC / Android 6-car Online Battle** via the default public relay (`gt3r.gameversions.com:47631`), zero-server LAN auto-discovery / direct IP, or an optional self-hosted `tools/gt3r-relay` server — including Protocol 8 online mod course & axle wheel downloads in the lobby! *(⚠️ **CFW Wi-Fi Safety**: Always keep **Atmosphère DNS MITM / Exosphere** enabled on CFW Switches before connecting to Wi-Fi!)*<br>• **Upstream `GT4 Revisited v0.4.1` (`2be85efd`) + `gt3r v0.11.1` (`91905059`) Merged**: Completely redesigned **landscape dual-column menus** (Home launcher, Vehicle Catalog, Car/Course pickers, Saved Games, Settings sidebar — seamless for both controller & touch), **up to 32-car custom offline grids** (Quick Race & Event Creator with multi-page results), direct in-race Pause `SUSPEND` save/resume, **Frame Rate Target** (`30` / `60` / `Unlimited`, Switch defaults to `60`), plus upstream random race freeze fixes, wheel motion blur, and Spec II fixes.<br>• **Complete 4-Language Localization (EN / 简体中文 / 繁體中文 / 日本語)** across every new `v0.4.1` & `gt3r v0.11.1` landscape screen, dialog, and Home `Language` tile. Upgrading from `v0.2.1` / `v0.2.2` / `v0.3.0` **only requires installing `01_GT4R_v0.4.1_Base.nsp`** (`02 DLC1` & `03 DLC2` are unchanged!). |
| **⓪ Upstream `GT4 Revisited v0.3.0` + `gt3r v0.10.0` Merged · All-Course CPU Optimization (Switch Grand Canyon Rally **7.25×** Faster) · 308 New 4-Language Strings · Rumble Strength Slider (`v0.3.0-switch-r1`)** | ✅ A full upstream major-version upgrade plus an all-course CPU bottleneck pass, while preserving every Switch-exclusive feature (Wave 16 locked 60 FPS, 16:9 widescreen menus, repacked `.gt4d` 3-disc packs, DLC1/DLC2, 4-language extra menu, Switch 3D HD Rumble):<br>• **All-Course CPU Optimization (measured on Citron GLES3)**: `grandcanyon` (Grand Canyon Rally) per-frame CPU work mean **27.62 → 3.81 ms (-86.2%, 7.25×)**, scene animation sync `anim.sync` **22.15 → 0.02 ms**; draw calls `grandcanyon` 383 → 191, `paris_rally` 601 → 310, `route5` 590 → 424, `icerace` 528 → 173, `assisi` 458 → 172, `tsukuba` 479 → 224. How: animated crowds/spectators moved to **GPU vertex morphing (`MorphPalette`) + a separate layered-model path + per-view lazy animation building**, `Runway` wall/triangle spatial indexes, allocation-free `Session` steps (`scratch` buffers + a 2-car-and-up parallel `SimPool`), reused `RaceSound` placement buffers, and the audio thread pinned to Core 2 with deferred mixing on multi-step frames. **After the merge, draw-call and `anim.sync` counters re-measured identical to the pre-merge build on all 9 test courses.**<br>• **Upstream `GT4 Revisited v0.3.0` (`ecdaa204`) + `gt3r v0.10.0` (`4afe5303`) merged**: upstream's official **Spec II / Online Test (`SCUS_974.36`)** implementation (replacing this fork's r5 hooks while keeping automatic Spec II detection for Switch `.gt4d` packs), the reworked **Online Battle lobby (CPU cars, car rules, tire limits, car setup, driving assists)**, mod liveries / wheels / events, vertical-cluster road collision `cluster_at()`, **Rumble strength**, mouse steering, the Spec II notice screen, and more (`GT3R_SHADER_MODS` stays off on Switch).<br>• **308 new 4-language strings (English / 简体中文 / 繁體中文 / 日本語)**: every new `v0.3.0` screen — online lobby, car rules, Spec II notice, pause menu, controls settings — is fully translated.<br>• **`Rumble strength` now drives Switch 3D HD Rumble**: the in-game slider (0–200%) linearly scales both Joy-Con / Pro Controller actuators; the Plan B 16:9 menus also cover upstream's new prize-car roulette (`PrizeRoulette`). |
| **① 16:9 Widescreen Menu Backdrops, World Map & True-16:9 3D Car Stages Across All 3 Discs (`r3`)** | ✅ Eliminates 4:3 black sidebars across **GT4 Spec II**, **Retail GT4 CN**, and **GT4 Prologue** while keeping every 2D button, label, logo, dialog, and pointer/touch hitbox 100% centered and unstretched:<br>• **True-16:9 3D Showroom Stages & Models**: `MenuCars` and `MenuModels` widen their asymmetric camera frustums to true 16:9 (`[-beside, 640 + beside]`) so Arcade/Dealership/Prize 3D car stages, reflections, and shadows fill the entire widescreen display with zero distortion.<br>• **True-16:9 GT World Map & Photo Travel Map**: Full-page `ScrollWindow` / `PhotoMapWindow` viewports widen horizontally to reveal the genuine GT4 World Map edge-to-edge.<br>• **Smart Seamless Backdrops, Looping Videos & Periodic Checkerboards**: Full-screen looping menu videos (Title Ford GT, Mode Selection, Course Categories, Track Previews) aspect-fill cleanly edge-to-edge; pre-baked checkerboard textures (`LangRoot`, `OptionRoot`, `NameEntry`) auto-detect their tile period for seamless infinite tiling; edge-anchored sidebars (`MakerRoot`), studio gradients (`UsedCarRoot`), and dealership hero photos (`DealerRoot`, `SchoolRoot`) seamlessly extend or softly feather into ambient wings; loading screens, block/trail transitions, and fade-outs match full 16:9.<br>• **Live Display Toggle**: Added **Settings → Display → Menu aspect** (`16:9 Widescreen` *(default)* / `4:3 Classic`), localized in all 4 languages with 0 missing glyphs. |
| **② Switch Camera Drift Fix + Latest Upstream `v0.2.2` (Mid-Race Suspend & Resume / Motion Blur / Roof Camera / Weather) + 100% 4-Language UI Translation (`r2`)** | ✅ Three major upgrades across controls, upstream features, and complete localization:<br>• **Switch Race Camera Right-Drift Fixed + Auto-Migration**: Removed erroneous `RY = pad.lefty` and `RX = pad.rightx` default bindings from `switch_race_bindings()` (which caused steering slightly downward or using the right stick for throttle/brake to drift or snap the camera sideways). Existing `sdmc:/switch/gt4r/config.ini` files are **automatically migrated on boot** so upgrading players get the fix without resetting their config.<br>• **Latest Upstream `GT4 Revisited v0.2.2` (`8dc1a403`) & `gt3r` (`0f3e7432`) Merged**: Adds **Suspend & Resume mid-race** (pause any race → Exit → **SUSPEND & EXIT** and resume anytime from the Hub or GT Mode map), **driving motion blur**, **mod course weather & custom courses**, **Settings → About**, **mod wheel `race_texture`/`race_blur` & rim highlight clamp**, **custom camera Roof mount**, **replay benchmark profiler**, and **async mod removal** — while preserving 100% of Switch Wave 16 60 FPS and Spec II features.<br>• **100% 4-Language Extra UI & Shared Engine UI Localization (0 Missing Glyphs)**: Translated every remaining screen and shared `gt3r` tool UI into **English / 简体中文 / 繁體中文 / 日本語** — including **Save Editor, Quick Race, Car Picker, Car Database, Event Creator, Online Lobby, Replay Timeline, Video Export, Camera Editor, On-Screen Keyboard, File Browser, Model Viewer, Touch Editor, Suspended Races, and Settings**. Expanded embedded `NotoSansCJK-Subset.otf` (6,473 glyphs) with verified **0 missing glyphs** across all 4 languages. |
| **② Upstream `v0.2.2` (`gt3r v0.9.7`) Merged + Wave 16 60 FPS Stack (`r1`)** | ✅ Full merge of upstream **`GT4 Revisited v0.2.2`** & **`gt3r v0.9.7`** while preserving 100% of Switch-exclusive features and Wave 16 optimizations:<br>• **Tile-GPU Rendering Boosts on Top of Wave 16**: Switch now defaults to **quarter-res off-screen tire smoke** (`smoke_picture = Smaller`, huge win on Wet Tsukuba & Gion), **1-sample env cube with pre-placed transforms** (`cube_placed_`), **opaque-texture `no_discard` promotion** (feeding more Switch `tex_array` scenery directly into Early-Z), **wet-road frustum skip**, **lighter menu car stage reflections** (`menu_car_stage = Smaller`), and **async menu car/music/results loading** (zero menu hitches).<br>• **Replay Scrubbing, Photo Modes & Clutch/H-Shifter**: Press **`-` (Select)** during a replay for timeline scrubbing (**ZL/ZR frame step, L/R -10s/+5s jump, B speed 0.25x–4x, touch drag**); press **R3** to toggle GT4 Photo Pause vs. Free Photo mode; bindable **clutch pedal + H-pattern Gears 1–7 & R**.<br>• **Race, Pit Stop, Event & System Polish**: Overhead **pit-lane camera, touch pit buttons, full B-Spec pit stop view**, **wrong-way sign**, **Driving Missions 25–34 countdown**, **B-Spec latest lap readout**, **championship resume preserving opponents/colors**, **all-hall custom Mod events** (timed races & full entry limits), **built-in Switch `sdmc:/` file browser**, **safe top-down screen close**, and **crash flight recorder**. |
| **② Exhaustive 3-Disc + Switch UI Zero-Missing-Glyph Audit & Fixes** | ✅ Audited every text source (`rtext/*.rt2`, `projects/*/*/rtext.rt2`, `description/*.gpb`, `textdata/`, `specdb/`, `.adc`, `.mproject`, `.strb`, and Switch extra UI) across all 3 built-in discs (**Retail GT4 CN `SCCS-60002`**, **GT4 Spec II SC/TC + PSP Cars MOD `SCUS-97436`**, and **GT4 Prologue CN Voice `SCAJ-20066`**) and fixed every remaining glyph & rendering gap:<br>• **Embedded `NotoSansCJK-Subset.otf` Last-Resort Rasterizer for `KanjiFace`**: Any character absent from every `.kf` file on a disc is automatically rasterized on demand into GT4's exact `22×22` cell geometry with matching outlined/plain palettes and cached in the GPU atlas.<br>• **Sub-`U+0300` Kanji Fallback & Prologue In-Race HUD CJK**: Fixed `< U+0300` fallback to `st.kanji`, routed `PrologueHud::draw_message()` through centered `text_wide()` with `big5.kf + unicode.kf` (8,473 glyphs) fallback merging, preserved per-fallback palettes, fixed UTF-8-safe ellipsis truncation, and verified 100% Switch 4-language UI glyph coverage. |
| **② Switch Hardware Feedback Fixes: Spec II Car Names & Purchasing, Rumble Tuning, Full CJK Fallback & Sleep/Wake Sharpness (`r6`)** | ✅ Fixed four major real-hardware bugs reported on Nintendo Switch:<br>• **Spec II (PSP Cars MOD) Missing Names, Unable to Buy & Clipped Dialog Buttons**: Fixed Adhoc VM `Op::ListAssign` scalar unpacking so `[res, debug_free] = BuyCarDialog::open(...)` assigns `res = 1` instead of `nil` (restoring purchasing for every new, used, and PSP car in Spec II!); added automatic `SpecDb` language fallback when `CAR_NAME_<lang>` is missing on disc (fixing blank car names and missing paint lists in Spec II Simplified Chinese `FR`); implemented GT4 Online / Spec II (`SCUS_974.36`) `packable` / `pack_children` / `pack_type_x/y` / `inner_pad_*` layout packing so `BuyCarDialog`'s `Cancel` / `Buy` buttons are 100% unclipped.<br>• **Clean Switch 3D HD Rumble for Digital Button Throttle/Brake**: Removed GT4's continuous `fx_drive`/`fx_brake` baseline rumble bleed from Switch HD Rumble and raised bump/ABS/wheelspin deadzones so accelerating or cruising on smooth asphalt with digital buttons is completely silent, keeping stereo kerbs, gravel/grass, genuine bumps, hard slides, ABS pedal pulses, heavy wheelspin, gear-shift kicks, rev-limiter taps, and directional crashes crisp and distinct.<br>• **Zero Missing Glyphs in Retail GT4 CN & Spec II**: Upgraded `KanjiFont` with per-glyph multi-font fallback chaining (`cn_menu.kf → cn_race.kf → tw_menu.kf → tw_race.kf → unicode.kf → big5.kf`) across menus, Race HUD, and extra UI, reducing all **261 missing glyphs** in retail GT4 CN (`rtext/CN.rt2`) to **0**.<br>• **Sharp 3D & HD Textures After Switch Sleep/Wake**: On Switch sleep/wake (`> 500 ms` frame gap) or dock/undock resize, restores full 3D render scale with a 5-second settle grace (raising Switch dynamic minimum from 60% to 75% and capping ceiling lock), clears stale `.gt4tpk` pack handles with automatic reopen-and-retry, and verifies/remounts `dlc1:/` and `dlc2:/` if Horizon OS invalidates them. |
| **② Complete Native C++ Implementation of All GT4 Spec II Features & `SCUS_974.36` Structures (`r5`)** | ✅ **Zero PS2 MIPS assembly hook gaps!** Every Spec II feature and `SCUS_974.36` (Online Public Beta) structural difference is now implemented natively in C++:<br>• **All 6 Spec II Cameras & Physics Tweaks**: Native **Bonnet (slot 6)**, **Spec II Roof (slot 7)**, **Interior / Cockpit (slot 18)**, **Raised Chase (slot 20)**, **GT3 Loose Chase spring physics**, and Spec II's camera pitch/nod-disable patch (`0x20B594`/`0x20B744`).<br>• **Spec II Settings & Save Persistence**: All 10 `MGame` hooks, 2 `MCarGarage` methods (`getPerformanceIndex`, `makeNew`), `MGame::withdrawnGT4`, and `MMyModule::GetHookSTDCVersion` work natively. **`Options → Spec II Settings`** (cameras, **Race Gauge Mode: Default / Always Analog / Always Digital**, randomizers, global ASM/TCS, etc.) persists via `entrance_addr` to both `gt4r-options.txt` and the authentic PS2 `OptionNetwork::entrance_addr` save offset (`0x39C6C`, cross-compatible with PCSX2 saves).<br>• **Overhauled Exhaust Audio & Transmission Whine**: Loads Spec II's `carsound/exh0..3/{id}` exhaust banks, supports 4-step **Transmission Volume** (Off / Low / Med / High), and parses `SCUS_974.36`'s 64-byte sound params + `kSpare=2` gains/afterfire tables (`gains=1 mics=1 params=1 afterfire=1`).<br>• **Gameplay, Physics & Dive Replay**: Native **Lap Override** (`overrideLaps`, preserving event payout multiplier), **Multi-Category AI** (`toggleMultiCategoryAI`), **Linear Trigger Sensitivity** (`toggleTriggerSensitivity`), **`Release::OnlineBeta`** program/physics table (removing cornering throttle-hold), and **`SCUS_974.36` Dive Replay** camera tables.<br>• **Full-Library Zero-Defect Model Audit**: Added `gt4tool model-audit`; verified all **4,867 Spec II files / 914 cars / 911 posed drivers** (including 350Z Roadster & F2007) and **4,477 GT4 CN files / 784 cars** with **0 issues**. |
| **② Spec II Open-Cockpit / F1 Driver & Pit-Crew Skinning Fix (`r4`)** | ✅ Implemented the **GT4 Online Public Beta / Spec II (`SCUS_974.36`) VU0-DMA `0xFD` packed skinning decoder** (`V3-16` positions, `V3-8` normals, `V4-5` RGB5A1 weights, `V3-8` unsigned bone offsets) in `mdls_skin.cpp`, completely eliminating exploding polygons on **Ferrari F2007, Formula GT, 350Z Roadster, open-top convertibles, classic racers, pit crews, and GT Auto mechanics**. |
| **③ Spec II Full Classic Gauges + Live Race HUD Style Toggle (`r3`)** | ✅ Mapped all 9 HUD layout & dial-face tables for **GT4 Spec II (`SCUS_974.36`)**, restoring full classic GT4 analog speedometer, tachometer, gear, G-meter, warning lamps, rear-view mirror, and minimap on Spec II. Added a 4-language live toggle under **Settings → Views & Replays → Race HUD style** to switch anytime between **Full gauges** *(default)* and **Minimal bar** *(applies live even from the mid-race pause menu)*. |
| **④ Native Switch 3D Stereo HD Rumble & Wireless / 3rd-Party Pad Hot-Plug** | ✅ Rebuilt `sdl3-nx` Switch controller & vibration driver with true dual-actuator (independent Left & Right low/high frequency bands) **3D HD Rumble** synthesized live from GT4 car physics: **stereo left/right kerb strips, per-wheel suspension bumps, gravel/grass off-road texture, tire slip scrub, 13.5 Hz ABS pulsing, throttle wheelspin, mechanical gear-shift kick, redline rev-limiter tap, and directional collision impacts**. Expanded Npad support for Pro Controller, 3rd-party BT/USB pads, GameCube Adapter, and wireless/wired **PS5 DualSense / PS4 / Xbox** pads via **Atmosphère MissionControl / sys-con** with zero OS popup interruptions and full dual-motor rumble forwarding *(Note: Sony's proprietary DualSense L2/R2 adaptive trigger resistance is not exposed by Horizon OS / MissionControl and remains PC-only)*. |
| **⑤ Spec II `NAME ENTRY` Softlock & Chinese HUD Missing Glyphs Fixed** | ✅ Fixed both stacked bugs causing Spec II's `Welcome to GT WORLD` (`NAME ENTRY`) to softlock on Switch (SDL3 Switch driver suppressing controller polling during text input + Adhoc VM array indexing failing on string digits like `parts[0]`/`parts[1]`), and switched Chinese in-race HUD rendering to the unified **2,836-glyph SC+TC font** (`cn_menu.kf` / `tw_menu.kf`), eliminating every missing character in both GT4 CN and Spec II B-Spec / race HUDs. |
| **⑥ FAT32-Native 3×NSP Architecture (`Base + DLC1 + DLC2`)** | ✅ Say goodbye to scattered SD ISOs, 15,763 loose PNGs, and PC split-NSP tools with `+A` Archive bits! Using `gt4tool repack-discs`, `gt4tool pack-texmod`, and `Pack-Gt4SwitchDlc.ps1`, 3 full discs are deduplicated via SHA-256 and packaged into **3 standalone standard `< 4 GiB` `.nsp` files (1 Base + 2 official `AllOnLaunch` AddOnContent DLCs)**. Download and install directly on Switch via DBI / Tinfoil / Awoo / Goldleaf in **any order** — only **1 HOME Menu icon** appears, and a 4-language prompt alerts you cleanly if DLC1 is missing. |
| **⑦ Complete Native GT4 Spec II (SC/TC + PSP Cars MOD) Support** | ✅ Full support for `SCUS_974.36` (Spec II): `ADCH007` audio container, direct ELF loader, modded `.mproject` tolerance, `Module::element`/`Module[nil]`, `carsound/exh0..3` overhauled exhausts, all 12 Spec II native hooks, full classic dashboard HUD, Dive Replay, VU0-DMA `0xFD` driver/pit-crew skinning, and **unsigned `0x08` GTM1/MDLS jump fix** (**914 cars / 4,867 model files audited with 0 issues**, including Ferrari F2007, Enzo Ferrari '02, Bugatti Veyron '09, Mazda Furai Concept '08, Nissan GT-R SpecV '09, Audi R8 LMS, and Corvette ZR1 C6). Select **US = Traditional Chinese** or **FR = Simplified Chinese** in-game. |
| **⑧ Wave 16 Switch Tegra X1 / Mesa GLES Locked 60 FPS** | ✅ Preserves all 16 rounds of Switch Tegra X1 / Mesa 20.1 GLES optimization — Early-Z `no_discard`, GPU vertex morphing, 2D texture-array batching, material palette UBO, dynamic CLUT buckets, `prepare_encode()` batching, and GLES `depth_prepass` `tex_array` stride fix — now layered with `gt3r v0.9.7` tile-GPU optimizations. Holds **locked 60 FPS** even on **Special Stage Route 5 (Night, 6-car grid) with HD track textures enabled**. |
| **⑨ 4-Language Live Extra UI + 33ms Single-File HD Pack + HOME NSP Hardening** | ✅ Press **`-` (Select)** on the title screen or GT World Map for live **English / 简体中文 / 繁體中文 / 日本語** switching and instant 3-disc hot-switching; 15,763 HD track textures pack into one indexed `replacements.gt4tpk` (**33 ms** startup!) shipped as optional **DLC2**; HOME Menu NSP enforces `VideoCapture = 0`, **4 MiB** `MainThreadStackSize`, full **3.28 GB** RAM, and an embedded 4K-supersampled 1080p *Presented by ArakiW* boot splash (`kSplashPng[]`). |

---

## Installation Guide

### Option 1: FAT32-Native 3×NSP Packaging (Self-Built Multi-Disc Pack, Zero PC Splitting)

Using Horizon OS native **AddOnContent (`AllOnLaunch`)** mounting (`romfs:/`, `dlc1:/`, `dlc2:/`), a full 3-disc + HD pack splits cleanly into 3 standard `< 4 GiB` `.nsp` files (~**8.38 GiB** total, zero SD-card ISOs required):

| # | Example Filename | Title ID | Approx. Size | Role | Contents |
|---|---|---|---|---|---|
| 01 | `01_GT4R_v0.4.1_Base.nsp` | `0100673400048000` | ~3.38 GiB | **Required Base** | Executable (`v0.4.1` / `gt3r v0.11.1`, Online enabled) + HD icon/splash + 3× `.gt4d` indexes + deduplicated pool first half (`pool.00`, `pool.01`) |
| 02 | `02_GT4R_v0.2.1_DataPack_DLC1.nsp` | `0100673400049001` | ~3.40 GiB | **Required DLC1** | Deduplicated pool second half (`pool.02`, `pool.03`) — unlocks all 3 built-in discs *(unchanged from `v0.2.1`/`v0.2.2`/`v0.3.0`)* |
| 03 | `03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp` | `0100673400049002` | ~1.60 GiB | **Optional DLC2** | Single-file `replacements.gt4tpk` (15,763 HD track textures) — optional *(unchanged from `v0.2.1`/`v0.2.2`/`v0.3.0`)* |

- **How to install**: Works identically on **FAT32** and **exFAT** SD cards — copy or download directly on Switch and install the Base + DLC1 (and optional DLC2) via **DBI / Tinfoil / Awoo / Goldleaf** in **any order**. Only **1 icon** appears on the HOME Menu!
- **Saves**: All saves, `config.ini`, and logs stay in `sdmc:/switch/gt4r/` and carry over automatically when upgrading.

### Option 2: Standalone Open-Source Release from GitHub (Bring Your Own `.iso` / `.chd`)

If you download the asset-free open-source build from **[Releases](https://github.com/ArakiW/GT4-revisited-Switch/releases)** (`gt4r.nsp` / `gt4r.nro`):
1. Install `gt4r.nsp` to your HOME Menu *(recommended for full 3.28 GB RAM)*, or place `gt4r.nro` in `sdmc:/switch/gt4r/gt4r.nro` and launch via **Title Override** (hold **R** while opening a game).
2. Place your legally dumped PS2 disc images (`.iso`, `.chd`, or FAT32 split folders `gt4.iso/00, 01`) and `config.ini` in **`sdmc:/switch/gt4r/`**. GT4R scans the folder automatically and lets you switch discs from **Settings → Disc & saves**.

> ⚠️ **Atmosphère Note**: Launching unsigned homebrew `.nsp` titles from the Switch HOME Menu requires up-to-date **sigpatches / `sys-patch`** matching your firmware.

---

## Default Switch Controls (Pro Controller / Dual Joy-Con)

| Action | Button / Stick |
|---|---|
| Steering | Left Stick (analog) / D-Pad |
| Accelerate / Brake | Right Stick Up / Down (analog), or **ZR** / **ZL** |
| Shift Up / Down | **A** / **X** |
| Handbrake / Camera View | **B** / **Y** |
| Reverse / Nitrous (NOS) | **L** / **R** |
| Look Behind | Right Stick Click (**R3**) |
| Pause / Skip Intro & Narration | **`+`** (Plus) |
| Open GT4R Extra Menu (Disc Switch / Language / Mods / Save Editor) | **`-`** (Minus / Select, on Title or World Map) |

---

## Building from Source & Packaging Your Own FAT32 3×NSP Set

```bash
# 1. Clone with the engine/gt3r submodule (v0.11.1)
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. Apply the Switch Wave 16 60 FPS + HD Rumble + GT4D/GT4T + DLC1/DLC2 + Spec II patch to engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch
#    (When building sdl3-nx from source, also apply switch/patches/sdl3-nx-hd-rumble.patch for 3D HD Rumble & wireless hot-plug)

# 3. Cross-compile gt4r (ELF + NRO) for Switch
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

To pack your own legally dumped PS2 ISOs + HD texture pack into 3 FAT32-native `< 4 GiB` NSPs *(requires your own local `prod.keys`)*:

```powershell
# 1. Unpack & SHA-256 deduplicate ISOs (produces *.gt4d indexes + < 1.9 GiB pool.00..03 shards)
gt4tool repack-discs ./staging/discs `
  01_GT4_CN.gt4d="GT4 CN"=gt4.iso `
  02_GT4_SpecII_PSP.gt4d="GT4 Spec II"=spec2.iso `
  03_GT4_Prologue_CN.gt4d="GT4 Prologue"=prologue.iso

# 2. (Optional) Pack an HD texture mod into a single indexed replacements.gt4tpk
gt4tool pack-texmod ./mods/gt4_retexture ./staging/dlc2_romfs/mods/gt4_retexture

# 3. Partition into < 4 GiB RomFS directories:
#    - base_romfs/discs/: all *.gt4d + pool.00 + pool.01
#    - dlc1_romfs/discs/: pool.02 + pool.03
#    - dlc2_romfs/mods/:  packed replacements.gt4tpk mod directory

# 4. Pack Base NSP (TitleId=0100673400048000, AddOnContentBaseId=0x0100673400049000, AllOnLaunch)
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchNsp.ps1 `
  -Out 01_GT4R_v0.4.1_Base.nsp -RomfsDir ./staging/base_romfs

# 5. Pack DataPack DLC1 NSP (TitleId=0100673400049001)
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchDlc.ps1 `
  -RomfsDir ./staging/dlc1_romfs -Out 02_GT4R_v0.2.1_DataPack_DLC1.nsp -TitleId 0100673400049001

# 6. (Optional) Pack HD Tracks DLC2 NSP (TitleId=0100673400049002)
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchDlc.ps1 `
  -RomfsDir ./staging/dlc2_romfs -Out 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp -TitleId 0100673400049002
```

> To build a standalone asset-free HOME Menu NSP (that loads ISOs from `sdmc:/switch/gt4r/`), omit `-RomfsDir` when running `Pack-Gt4SwitchNsp.ps1`.

---

## Credits & Legal Notice

- Upstream engine projects: [matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- Toolchains & libraries: [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Nintendo Switch port, Wave 16 60 FPS optimization, Spec II compatibility, multi-disc deduplication & FAT32 3×NSP DLC packaging: **[ArakiW](https://github.com/ArakiW)**

> *Gran Turismo 4* and all associated trademarks, cars, tracks, and audio assets are copyright © Sony Interactive Entertainment / Polyphony Digital. This project is a free, open-source engine reimplementation port for educational and preservation purposes — strictly non-commercial and never for resale.

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
