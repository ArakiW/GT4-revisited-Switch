# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

[简体中文](README.md) | **English** | [Upstream README](README_UPSTREAM.md)

A native **Nintendo Switch** port and deep **60 FPS** optimization of **GT4 Revisited `v0.2.1`** (engine `gt3r v0.9.6`), featuring Wave 16 Tegra X1 / Mesa OpenGL ES 3.2 pipeline optimizations, native **GT4 Spec II (SC/TC + PSP Cars MOD)** support, **multi-disc SHA-256 deduplicated All-in-One RomFS packaging (`GT4D` + `GT4T`)**, guaranteed **FAT32 Switch installation**, 4-language extra menus (**English / 简体中文 / 繁體中文 / 日本語**), and a built-in **Save Editor**.

> **Legal Disclaimer**: This repository contains **only the open-source engine port, Nintendo Switch optimization layer, disc-repack tooling (`gt4tool repack-discs` / `pack-texmod`), and NSP build scripts**. **No PlayStation 2 disc images (`.iso` / `.chd` / `.gt4d`), texture packs, Sony/Polyphony Digital copyrighted assets, console keys, or proprietary SDK binaries are included or distributed.** Supply your own legally dumped game discs. See [README_UPSTREAM.md](README_UPSTREAM.md) for upstream project details.

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![Version](https://img.shields.io/badge/upstream-v0.2.1%20(gt3r%200.9.6)-blue)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## Feature Highlights (`v0.2.1-switch-r1`)

| Feature | Status & Details |
|---|---|
| **Upstream `v0.2.1` + `gt3r v0.9.6` Base** | ✅ Full merge of upstream v0.2.1 features — Event Creator, rendering & physics fixes, new display/audio/online settings (`car_detail`, `draw_distance`, `generate_mod_lods`, `texture_compression`, audio interpolation & voice count, resolution beside FPS, join-code toggle) while preserving Switch 60 FPS defaults. |
| **Wave 16 Locked 60 FPS Optimization** | ✅ All 16 rounds of Switch Tegra X1 / Mesa 20.1 GLES optimization preserved — Early-Z `no_discard`, GPU vertex morphing, 2D texture-array batching, material palette UBO, dynamic CLUT buckets, `prepare_encode()` draw batching, and GLES `depth_prepass` `tex_array` stride fix. Holds **~6.1 ms/frame (~428 draw calls) = locked 60 FPS** even on **Special Stage Route 5 (Night, 6-car grid) with HD track textures enabled**. |
| **Unpacked & Deduplicated All-in-One NSP (`GT4D` + `GT4T`)** | ✅ New `gt4tool repack-discs` + `gt4tool pack-texmod` pipeline unpacks multiple PS2 ISOs, deduplicates identical assets across discs by SHA-256 (shrinking 3 full discs from 11.46 GB to 7.23 GB losslessly across `< 1.9 GB` `pool.00..03` shards), and packs 15,763 HD textures into a single indexed `replacements.gt4tpk` file (**33 ms** startup indexing on Switch!) so everything ships inside ONE self-contained HOME Menu `.nsp` — no SD-card ISOs required. |
| **GT4 Spec II (SC/TC + PSP Cars MOD) Support** | ✅ Native support for `SCUS_974.36` (Spec II): `ADCH007` audio container, direct ELF loader, modded `.mproject` tolerance, `Module::element`/`Module[nil]`, `sound_gt/` + `carsound/` audio paths, Chinese `tw_menu.kf`/`cn_menu.kf` font fallback, and **unsigned `0x08` GTM1/MDLS jump fix** (fixing PSP-ported cars such as Chevrolet Corvette ZR1 C6). Choose **US = Traditional Chinese** or **FR = Simplified Chinese** in-game. *(Note: Spec II patches that rely on PS2 MIPS ELF assembly hooks do not run; all cars, tracks, database, scripts, and audio run natively.)* |
| **3-Disc Hot-Switch & 4-Language Extra UI** | ✅ Press **`-` (Select)** on the title screen or GT Mode map to open the GT4R extra menu with instant **English / 简体中文 / 繁體中文 / 日本語** switching (embedded SIL OFL Noto Sans CJK subset) and hot-switch between built-in RomFS discs plus any extra `.iso` / `.chd` / split-ISO files placed in `sdmc:/switch/gt4r/`. |
| **FAT32-Ready 64-bit NSP & Real-Hardware Hardening** | ✅ Standard 3-NCA 64-bit NSP verified with `hactool -y` (48-bit CNMT content size, trailing 32-byte CNMT digest, full 6-level IVFC SHA-256 verification), `VideoCapture = 0`, **4 MiB** `MainThreadStackSize`, **1 MiB** worker thread stacks, full **3.28 GB** RAM, and automatic broken-path fallback when upgrading from older SD-ISO configs. |
| **Crisp 1080p Embedded Boot Splash** | ✅ 4K-supersampled 1920×1080 *Presented by ArakiW* splash screen compiled directly into the binary (`kSplashPng[]`). |

---

## FAT32 Switch SD Card Installation Guide (Large All-in-One NSP)

Nintendo Switch Horizon OS **natively supports installing NSPs larger than 4 GiB onto FAT32 SD cards** — during installation, Horizon OS automatically stores NCAs larger than 4 GiB as split 4 GiB directories inside `Nintendo/Contents/registered/` (exactly like 16 GiB retail Switch titles).

### Method 1: DBI MTP / USB Direct Install *(Recommended — Zero Splitting Needed on FAT32!)*
1. Launch **DBI** on your Switch, select **`Run MTP responder`**, and connect to your PC via USB.
2. Open the **`Switch`** drive in Windows Explorer → **`5: MicroSD Install`**.
3. Drag and drop the single `.nsp` directly into **`5: MicroSD Install`**. DBI streams and installs it straight onto your FAT32 SD card with no 4 GiB file limit!
4. Also works directly with **Tinfoil (USB/NUT)** and **Awoo / TinWoo (USB)**.

### Method 2: Offline FAT32 SD Card Reader (No USB Cable)
If you only have a FAT32 SD card reader, use the bundled **[`switch/tools/Split-NSP-For-FAT32-SD.bat`](switch/tools/Split-NSP-For-FAT32-SD.bat)** (or `Split-NSP-For-FAT32-SD.ps1`):
1. Drag and drop your large `.nsp` onto **`Split-NSP-For-FAT32-SD.bat`**.
2. The script creates a standard Switch split-NSP folder `xxx.nsp\` containing `00`, `01`, `02` (`4 GiB - 64 KiB` per chunk) and sets the required FAT32 Archive attribute (`attrib +A`).
3. Copy the entire `xxx.nsp` folder onto your FAT32 SD card and install it via **DBI / Tinfoil / Awoo / TinWoo**.

> ⚠️ **Atmosphère Note**: Launching unsigned homebrew `.nsp` titles from the Switch HOME Menu requires up-to-date **sigpatches / `sys-patch`** matching your firmware. All saves, `config.ini`, and logs stay in `sdmc:/switch/gt4r/` and are preserved across NSP updates.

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
| Open GT4R Extra Menu (Disc Switch / Save Editor / Mods / Language) | **`-`** (Minus / Select, on Title or World Map) |

---

## Building from Source & Repacking Your Own All-in-One NSP

```bash
# 1. Clone with the engine/gt3r submodule (v0.9.6)
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. Apply the Switch Wave 16 60 FPS + GT4T + Spec II patch to engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch

# 3. Cross-compile gt4r (ELF + NRO) for Switch
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

To pack your own legally dumped PS2 ISOs + HD texture pack into a single deduplicated RomFS NSP:
```powershell
# 1. Unpack & SHA-256 deduplicate ISOs into a RomFS staging directory
gt4tool repack-discs ./romfs/discs `
  01_GT4_CN.gt4d="GT4 CN"=gt4.iso `
  02_GT4_SpecII_PSP.gt4d="GT4 Spec II"=spec2.iso `
  03_GT4_Prologue_CN.gt4d="GT4 Prologue"=prologue.iso

# 2. (Optional) Pack an HD texture mod into a single indexed replacements.gt4tpk
gt4tool pack-texmod ./mods/gt4_retexture ./romfs/mods/gt4_retexture

# 3. Build a 64-bit 3-NCA All-in-One NSP (requires your own local prod.keys)
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchNsp.ps1 `
  -Out GT4-Revisited-Switch-v0.2.1-AllInOne.nsp `
  -RomfsDir ./romfs
```

---

## Credits & Legal Notice

- Upstream engine projects: [matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- Toolchains & libraries: [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Nintendo Switch port, Wave 16 60 FPS optimization, Spec II compatibility, multi-disc deduplication & NSP packaging: **[ArakiW](https://github.com/ArakiW)**

> *Gran Turismo 4* and all associated trademarks, cars, tracks, and audio assets are copyright © Sony Interactive Entertainment / Polyphony Digital. This project is a free, open-source engine reimplementation port for educational and preservation purposes — strictly non-commercial and never for resale.

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20Cold%20Cola%20%7C%20请我喝冰可乐-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
