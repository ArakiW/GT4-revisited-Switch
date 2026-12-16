================================================================
  GT4 Revisited v0.2.1 (Nintendo Switch Port - Locked 60 FPS)
  Maintainer: ArakiW  GitHub: https://github.com/ArakiW/GT4-revisited-Switch
================================================================

[Highlights in v0.2.1-switch-r1]
1. Upgraded to upstream GT4 Revisited v0.2.1 (engine gt3r v0.9.6) while
   preserving all Wave 16 Switch 60 FPS GPU/CPU optimizations (Route 5
   Night 6-car race + HD Track Retextures runs at ~6.1 ms/frame = 60 FPS).
2. All-in-One Deduplicated RomFS Architecture (GT4D + GT4T):
   - Multiple PS2 ISOs unpacked, SHA-256 deduplicated into <1.9 GB pool
     shards, and bundled inside a single self-contained HOME Menu NSP
     (no SD-card ISOs needed!):
       * GT4 (China, Simplified Chinese - SCCS-60002)
       * GT4 Spec II (SC/TC + PSP Cars MOD - SCUS-97436; US=TC / FR=SC)
       * GT4 Prologue (CN Voice Driving Academy - SCAJ-20066)
   - 15,763 HD track textures packed into a single indexed .gt4tpk file
     (indexes in ~33 ms on boot!).
3. Instant 4-language extra UI: English / 简体中文 / 繁體中文 / 日本語.
4. Real-hardware NSP stability: VideoCapture=0, 4 MiB MainThreadStackSize,
   1 MiB worker thread stacks, full 3.28 GB application RAM.

----------------------------------------------------------------
[Installing Large All-in-One NSP on FAT32 Switch SD Cards]
Horizon OS natively installs >4 GiB NSPs onto FAT32 SD cards (splitting
installed NCAs automatically inside Nintendo/Contents/registered/).

* Method 1: DBI MTP / USB Direct Install (Recommended, Zero Splitting!)
  1. Open DBI on Switch -> "Run MTP responder", connect USB cable to PC.
  2. Open Switch -> "5: MicroSD Install" in Windows Explorer.
  3. Drag & drop GT4-Revisited-Switch-v0.2.1-AllInOne.nsp directly in!
  (Also works via Tinfoil USB/NUT and Awoo / TinWoo USB.)

* Method 2: Offline FAT32 SD Card Reader (No USB Cable)
  1. Drag & drop the .nsp onto Split-NSP-For-FAT32-SD.bat.
  2. Copy the generated xxx.nsp\ folder (00, 01, 02 with +A Archive bit)
     onto your FAT32 SD card and install via DBI / Tinfoil / Awoo / TinWoo.

Saves, config.ini, and logs remain in sdmc:/switch/gt4r/ across updates.

----------------------------------------------------------------
[Switching Discs / Language / HD Mod In-Game]
1. Press Minus (- / Select) on the title screen or GT Mode world map to
   return to the GT4R Extra Menu.
2. Language: Select "Language" (or top of Settings -> Disc & saves) to
   switch between English / 简体中文 / 繁體中文 / 日本語.
3. Discs: Open "Discs..." (Settings -> Disc & saves) to hot-switch any
   built-in disc (extra .iso/.chd files in sdmc:/switch/gt4r/ also work).
4. HD Track Pack: Toggle under Settings -> Mods.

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
