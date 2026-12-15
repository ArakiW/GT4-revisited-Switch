# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

[简体中文](README.md) | **English** | [Upstream README](README_UPSTREAM.md)

A native **Nintendo Switch** port and deep **60 FPS** optimization of **GT4 Revisited** (the C++ engine reimplementation of *Gran Turismo 4*), featuring Wave 16 Tegra X1 / Mesa GLES pipeline optimizations, an installable Switch HOME Menu **`.nsp`** package with a razor-sharp embedded **1080p** boot splash, full Simplified Chinese GT4 support, hot-switching into the **GT4 Prologue Chinese-Voice Driving Academy** disc, Switch-optimized **v3.0.4 HD Retexture Pack** compatibility, and a built-in **Save Editor**.

> **Legal Disclaimer**: This repository contains **only the open-source engine port and Nintendo Switch optimization layer**. **No PlayStation 2 disc images (`.iso` / `.chd`), Sony/Polyphony Digital copyrighted assets, console keys, or proprietary SDK binaries are included or distributed.** Bring your own legally dumped game discs. See [README_UPSTREAM.md](README_UPSTREAM.md) for upstream project details.

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Language](https://img.shields.io/badge/language-C%2B%2B20-blue)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## Feature Highlights

| Feature | Status & Details |
|---|---|
| **Wave 16 Locked 60 FPS Optimization** | ✅ 16 rounds of Switch (Tegra X1 / Mesa 20.1 / OpenGL ES 3.2) GPU & CPU optimization — GLES draw batching, animated-model precomputation, lamp occlusion culling, staggered wet-road & env-cube reflections, and Mesa-aware dynamic resolution. Holds **60 FPS** even on heavy tracks like **Special Stage Route 5 (Night, 6-car grid)**. |
| **Installable Switch HOME Menu NSP (r3 Stability Hardening)** | ✅ Standard 3-NCA CFW **`gt4r.nsp`** (Title ID `0x0100673400048000`) audited against Horizon OS KAC/SAC — `VideoCapture = 0` (`Disable`) to avoid capture-buffer conflicts on newer firmwares, **4 MiB** `MainThreadStackSize`, **1 MiB** wrapped worker thread stacks (replacing libnx's 128 KB default), and full **3.28 GB** application RAM. `gt4r.nro` is also provided. |
| **Native FAT32 & exFAT Support (Zero-Overhead Split-ISO)** | ✅ Built-in transparent multi-part reader in `gt3r::File`: reads side-by-side **`gt4.iso.00` + `gt4.iso.01`** (each `<= 3.00 GiB`), split folders **`gt4.iso/00` + `01`** (works even without the Horizon Archive bit), and single-file `gt4.iso` / `.chd` at full native speed with zero decompression overhead! |
| **Crisp 1080p Embedded Boot Splash** | ✅ 4K-supersampled 1920×1080 *Presented by ArakiW* splash screen compiled directly into the binary (`kSplashPng[]`) and locked on for Switch builds so it cannot be accidentally deleted or disabled externally. |
| **Full Simplified Chinese GT4 & Multi-Region Discs** | ✅ Verified with *Gran Turismo 4* Simplified Chinese (`SCCS-60002 v1.00`) as well as standard GT4 PS2 disc dumps — 700+ cars, full GT Mode career, Arcade Mode, licenses, and saves. |
| **GT4 Prologue Chinese-Voice Tutorial Disc Hot-Switching** | ✅ Full support for *Gran Turismo 4 Prologue* Asia Traditional Chinese (`prologue.iso` / `SCAJ-20066 v1.00`), featuring the **46-lesson Driving Academy with full Mandarin Chinese instructor voiceover**. Switch seamlessly between discs inside **`Discs...`** without restarting! |
| **Switch 60 FPS HD Retexture Pack Support (v3.0.4)** | ✅ Supports mounting Switch-optimized track texture packs in `sdmc:/switch/gt4r/mods/` (DDS→PNG converted, >4096 skybox seams fixed, >256 textures bucket-snapped to keep 60 FPS without VRAM spikes). Toggleable anytime under `Mods`. |
| **Built-in Save Editor** | ✅ Edit Credits (up to `99,999,999 Cr.`), add cars to your garage, and unlock licenses/events directly on the Switch (automatically keeps a backup of the original save). |
| **Unified SD Layout, 4-Language UI & Disc Auto-Scan (r4)** | ✅ Everything lives cleanly under `sdmc:/switch/gt4r/`; the GT4R Hub, Setup, and `Discs...` extra menus support instant **English / 简体中文 / 繁體中文 / 日本語** switching (with embedded SIL OFL Noto Sans CJK glyphs + Switch system language auto-detect) and **automatically scan `sdmc:/switch/gt4r/` for any `.iso` / `.chd` / FAT32 split filename** (including Traditional Chinese GT4 Prologue `SCAJ-20066` under any filename!). |

---

## Quick Install Guide

### 1. Download Release Files
Go to [Releases](https://github.com/ArakiW/GT4-revisited-Switch/releases/latest) and download:
- **`gt4r.nsp`** *(Recommended: installs straight onto the Switch HOME Menu)*
- **`gt4r.nro`** *(Optional: for launching via Homebrew Menu)*
- **`config.ini`** *(Pre-tuned Switch 60 FPS defaults + dual-disc quick list)*

### 2. Prepare Your SD Card (**FAT32** & **exFAT** Both Supported!)
> **FAT32-Friendly Support (Added in `v0.1.5-switch-r2`)**: A full GT4 DVD9 dump (`gt4.iso`, ~5.73 GB) exceeds FAT32's 4 GB single-file limit. `gt4r` now transparently reads **multi-part split ISOs** at full native speed with zero CPU decompression overhead:
> - **FAT32 SD Cards (Recommended Universal Layout)**: Split `gt4.iso` into `<= 3.00 GiB` chunks (`3,221,225,472` B) named **`gt4.iso.00` + `gt4.iso.01`** (or a split directory **`gt4.iso/00` + `01`** — works even without the Archive bit!). Leave `config.ini` pointing to `sdmc:/switch/gt4r/gt4.iso` and `gt4r` joins them automatically.
> - **exFAT SD Cards**: Works identically with either a single `gt4.iso` file or split `gt4.iso.00` + `gt4.iso.01` chunks.
> - **Zero-Config Auto-Discovery**: Even if `config.ini` is omitted on a fresh NSP install, Switch builds automatically detect `gt4.iso` (single or split) / `prologue.iso` inside `sdmc:/switch/gt4r/`.

Place the config and your own legally dumped PS2 disc image(s) into **`sdmc:/switch/gt4r/`**:

```text
sdmc:/
└── switch/
    └── gt4r/
        ├── gt4r.nsp                  # Installable HOME Menu NSP (DBI / Tinfoil / Awoo)
        ├── gt4r.nro                  # Optional Homebrew Menu NRO
        ├── gt4r.nacp                 # Homebrew Menu metadata
        ├── config.ini                # Switch 60 FPS preset & dual-disc list
        ├── gt4.iso.00 + gt4.iso.01   # FAT32-safe split chunks (<= 3 GiB each; works on FAT32 & exFAT)
        │                             # (or single intact gt4.iso on exFAT, or gt4.iso/00 + 01 folder)
        ├── prologue.iso              # Optional: Your own GT4 Prologue Chinese-Voice disc (1.87 GB, SCAJ-20066)
        └── mods/                     # Optional: Switch-optimized HD texture packs
```

### 3. Install & Launch
- **NSP (Recommended)**: Install `gt4r.nsp` using DBI, Tinfoil, or Awoo Installer, then launch **GT4 Revisited** directly from the Nintendo Switch HOME Menu.
  > ⚠️ **Atmosphère Note**: Launching unsigned homebrew `.nsp` titles from the Switch HOME Menu requires up-to-date **sigpatches / `sys-patch`** matching your firmware. If Horizon OS refuses to start unsigned titles, update `sys-patch` / sigpatches or hold **R** on any game to launch `gt4r.nro` via full-memory Homebrew Menu.
- **NRO (Homebrew Menu)**: **Must hold R** while opening any installed title on the Switch HOME Menu to enter full-memory Homebrew Menu, then launch **GT4 Revisited**.
  > ⚠️ **Do NOT launch from Album / Applet Mode (`Program: 010000000000100D`)!** Applet Mode only grants ~350–442 MB RAM and can trigger Atmosphère **`2168-0001`** crashes when selecting modes or loading 3D car menus/HD textures. `r3` detects Applet Mode (auto-pauses HD texture packs and displays an on-screen warning), but full **3.28 GB** RAM via `gt4r.nsp` or Title Takeover (hold **R**) is strongly recommended.

---

## How to Switch to the *GT4 Prologue* Chinese-Voice Tutorial Disc (`prologue.iso`)

*Gran Turismo 4 Prologue* (`SCAJ-20066`) includes a unique **46-lesson Driving Academy** with **full official Mandarin Chinese instructor voice narration** covering braking points, apexes, throttle control, and racing lines — ideal for newcomers and collectors alike.

With both `gt4.iso` and `prologue.iso` inside `sdmc:/switch/gt4r/`, switch in **3 steps without restarting**:

1. **Return to the GT4R Home Menu**: On the *Gran Turismo 4* title screen (or GT Mode world map), press the **`-` (Minus / Select)** button on your controller (or tap **`GT4R menu`** in the bottom-left corner in handheld mode).
2. **Open the Disc Library**: Scroll down to **`Discs...`** and press **A** (`SETTINGS → Disc & saves`).
3. **Hot-Switch to `prologue.iso`**: Under `Discs opened before`, highlight **`prologue.iso`** and press **A (`open`)**. The app immediately hot-switches into *Gran Turismo 4 Prologue*!

> 💡 **Switching Back**: To return to full *Gran Turismo 4*, press **`-` (Select)** on the Prologue title screen → **`Discs...`** → select **`gt4.iso`** and press **A**. `config.ini` automatically remembers your last played disc on the next boot.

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
| Pause | **`+`** (Plus) |
| Return to GT4R Hub (Disc Switch / Save Editor / Mods) | **`-`** (Minus / Select, on Title or World Map) |

---

## Building from Source (Nintendo Switch)

This repository includes the full Switch port source, CMake cross-compilation toolchain, NSP templates, and the `engine/gt3r` Wave 16 60 FPS patch:

```bash
# 1. Clone the repository with the engine/gt3r submodule
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. Apply the Switch Wave 16 60 FPS engine optimization patch to engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch

# 3. Cross-compile with devkitA64 + switch-mesa + SDL3-Switch
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

This produces `build-switch/gt4r` (ELF) and `build-switch/gt4r.nro`. NSP metadata templates and packaging script are located in [`switch/nsp/`](switch/nsp/) and [`switch/tools/Pack-Gt4SwitchNsp.ps1`](switch/tools/Pack-Gt4SwitchNsp.ps1) (packaging an NSP requires your own locally dumped Switch keys).

---

## Credits & Legal Notice

- Upstream engine projects: [matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- Toolchains & libraries: [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Nintendo Switch port, Wave 16 60 FPS optimizations & NSP packaging: **[ArakiW](https://github.com/ArakiW)**

> *Gran Turismo 4* and all associated trademarks, cars, tracks, and audio assets are copyright © Sony Interactive Entertainment / Polyphony Digital. This project is a free, open-source engine reimplementation port for educational and preservation purposes — strictly non-commercial and never for resale.

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
