# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cold%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

**简体中文** | [English](README_EN.md) | [Upstream README](README_UPSTREAM.md)

将《跑车浪漫旅 4》（Gran Turismo 4）C++ 原生重制引擎 **GT4 Revisited `v0.2.1`**（底层共享引擎 `gt3r v0.9.6`）移植并深度优化至 **Nintendo Switch**，支持全程稳定 **60 FPS**、**《GT4》国行简体中文正式版**、**《GT4 Spec II》繁简中文 + PSP 车辆 MOD 原生支持**、**《GT4 序章》官方中文配音教学盘热切**、**多盘去重解包重组一体化大 NSP 架构（`GT4D` + `GT4T`）**、**FAT32 完美安装**以及 **4 语种额外菜单**。

> **免责声明**：本仓库**仅包含开源引擎移植层、Switch 60 FPS 优化代码、多盘重组工具（`gt4tool repack-discs` / `pack-texmod`）与打包脚本**，**不包含任何 PlayStation 2 游戏光盘镜像（`.iso` / `.chd` / `.gt4d`）、高清贴图包、版权资产、主机密钥或官方 SDK 文件**。游戏数据须由玩家自行提取自合法拥有的原版光盘。上游原项目文档见 [README_UPSTREAM.md](README_UPSTREAM.md)。

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![Version](https://img.shields.io/badge/upstream-v0.2.1%20(gt3r%200.9.6)-blue)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## v0.2.1-switch-r1 核心特性一览

| 功能特性 | 状态与说明 |
|---|---|
| **同步上游 `v0.2.1` + `gt3r v0.9.6`** | ✅ 完整合入上游最新赛事编辑器（Event Creator）、视角与物理修复、画质设置项（车辆精细度、绘制距离、LOD 生成、音讯插值与同屏声道数、分辨率显示、联机房间码开关等），并在 Switch 端保留全部 60 FPS 最佳默认调校 |
| **Wave 16 全程 60 FPS 深度优化** | ✅ 完整保留 16 轮 Switch Tegra X1 / Mesa GLES 渲染优化（Early-Z `no_discard`、GPU 顶点变形、2D 纹理数组合批、材质调色板 UBO、动态 CLUT 桶、`prepare_encode()` 批处理及 GLES 深度预通道 `tex_array` 步长修复），**5 号高速夜赛（SSR5）6 车满编 + 高清贴图包实测单帧仅 ~6.1 ms（稳锁 60 FPS）** |
| **多光盘去重解包重组（`GT4D` + `GT4T`）** | ✅ 新增 `gt4tool repack-discs` 与 `gt4tool pack-texmod`：可将多张 PS2 ISO 彻底解包、按 SHA-256 跨盘去重（3 张完整光盘 11.46 GB 可无损压缩至 7.23 GB，且全部自动切分为 < 1.9 GB 的 `pool.00..03` 分片），并将 15,763 张高清贴图打包为单个索引文件 `replacements.gt4tpk`（开机仅需 **33 ms** 瞬时索引！），整合成**单个一体化桌面大 NSP**，装完即玩，SD 卡无需再放任何 ISO！ |
| **《GT4 Spec II》（繁简中文 + PSP 车辆 MOD）支持** | ✅ 原生支持 `SCUS_974.36`（Spec II）的 `ADCH007` 音频容器、直读主程序 ELF、`.mproject` 放宽校验、脚本 `Module::element`/`Module[nil]`、`sound_gt/` + `carsound/` 音效路径、中文字体回退以及 **MDLS/GTM1 无符号 `0x08` 跳转修复**（彻底修复 PSP 移植车如 Corvette ZR1 C6 等模型加载报错）。进游戏选 **US = 繁体中文**，**FR = 简体中文**（注：仅依赖 PS2 MIPS ELF 汇编钩子的 Spec II 扩展逻辑不会运行，其余全部车辆、赛道、数据与脚本均原生运行） |
| **三盘内置一键热切 + 四语种额外菜单** | ✅ 主界面按 **`-`（Select）** 进入 **GT4R 额外菜单**，实时切换 **简体中文 / 繁體中文 / English / 日本語**（内嵌 SIL OFL 思源黑体字库），并在「光盘与存档」中一键免重启热切 **《GT4》简中原版 / 《GT4 Spec II》+ PSP 车辆 MOD / 《GT4 序章》官方中文配音教学盘**，同时兼容继续读取 `sdmc:/switch/gt4r/` 内的额外自定义 `.iso` / `.chd` |
| **原生 Switch 主菜单 NSP（FAT32 完美安装 + 硬件级加固）** | ✅ 标准 3-NCA 64 位结构（48 位 CNMT 大小 + 完整 32 字节尾摘要 + 全量 IVFC SHA-256 校验），关闭录像缓冲（`VideoCapture=0`）、主线程栈 **4 MiB**、全部后台工作线程栈 **1 MiB**，直享完整 3.28 GB 应用内存，彻底杜绝相册模式 `2168-0001` 报错与大文件截断 |
| **1080p 超采样启动封面内置绑定** | ✅ 4K 超采样渲染的 1920×1080《由 ArakiW 敬献》启动封面编译进程序本体（`kSplashPng[]`） |

---

## FAT32 Switch 内存卡安装指南（一体化大 NSP 通用）

Nintendo Switch 的 **Horizon 系统原生支持在 FAT32 SD 卡上安装任意大于 4 GB 的大型 NSP 游戏**（系统会在安装时自动将大于 4 GiB 的 NCA 拆分为 `00`/`01`/`02` 子块存入 `Nintendo/Contents/registered/`，与《王国之泪》等 16 GB 正版大作原理完全一致）。

### 方式一：DBI USB / MTP 直装（强烈推荐，无需拆分，直接支持 FAT32！）
1. 在 Switch 上打开 **DBI**，选择 **`Run MTP responder`**，用数据线连接电脑。
2. 电脑上打开新出现的 **`Switch`** 设备 → 进入 **`5: MicroSD Install`**。
3. 直接把单个 `.nsp` 文件拖进 **`5: MicroSD Install`** 窗口即可自动流式安装到 FAT32 内存卡（无需先拷到 SD 卡，也不受 4 GB 单文件限制！）。
4. 同样支持 **Tinfoil (USB/NUT)**、**Awoo / TinWoo (USB)** 直装。

### 方式二：无数据线 / 纯读卡器离线安装 FAT32 SD 卡
如果只能拔出 FAT32 内存卡插电脑读卡器拷贝，使用仓库自带的 **[`switch/tools/Split-NSP-For-FAT32-SD.bat`](switch/tools/Split-NSP-For-FAT32-SD.bat)**（或 `.ps1`）：
1. 直接把大 `.nsp` 文件拖拽到 **`Split-NSP-For-FAT32-SD.bat`** 上。
2. 脚本会自动将其拆分为 Switch 标准分卷目录 `xxx.nsp\`（内含 `00`、`01`、`02`，每块 `4 GiB - 64 KiB`，并自动为文件夹打上 Horizon/DBI 所需的 **`+A` 归档属性**）。
3. 将整个 `xxx.nsp` 文件夹复制到 FAT32 内存卡根目录，插回 Switch 用 **DBI / Tinfoil / Awoo / TinWoo** 选中该文件夹安装即可。

> ⚠️ **固件与签名提示**：安装自制未签名 `.nsp` 需在 **Atmosphère + 对应版本 `sys-patch` / sigpatches** 环境下运行。所有存档、`config.ini` 与日志均保存在 `sdmc:/switch/gt4r/`，覆盖更新 NSP 不会丢失任何存档！

---

## 游戏内切换三张内置光盘 & 画质包

1. **回到 GT4R 额外菜单**：在游戏标题页或 GT 生涯世界地图画面，按手柄上的 **减号键（`-` / Select）**（掌机模式也可直接点击角落的 **`GT4R menu`**）。
2. **切换界面语言**：进入 **`Language`**（或在 **`设置 → 光盘与存档`** 顶部）随时切换 **简体中文 / 繁體中文 / English / 日本語**。
3. **热切三张内置光盘**：在 **`设置 → 光盘与存档`**（或主菜单 **`光盘切换...`**）中直接选中任意内置光盘按 **A** 即可免重启切换：
   - **跑车浪漫旅 4（简中原版）**：完整国行简体中文正式版（`SCCS-60002`）
   - **GT4 Spec II（繁简中文+PSP车辆MOD）**：选 **US = 繁体中文**，**FR = 简体中文**，含大量 PSP 移植新车型与 Spec II 赛事内容
   - **跑车浪漫旅 4 序章（中文配音教程）**：官方 46 关全程中文语音驾驶学院（`SCAJ-20066`）
4. **开关内置高清赛道贴图包**：进入 **`设置 → 画质包/Mod`**，可直接开启/关闭内置的 `GT4 Retexture v3.0.4 (Switch 60FPS Tracks)`（15,763 张赛道高清贴图，已打包为单文件 `.gt4tpk` 零卡顿加载）。

---

## 手柄默认按键（Pro 手柄 / 双 Joy-Con）

| 操作 | 按键 |
|---|---|
| 转向 | 左摇杆 左右 |
| 油门 / 刹车 | 右摇杆 上推 / 下拉（线性），或 **ZR** / **ZL** |
| 升档 / 降档 | **A** / **X** |
| 手刹 / 切换视角 | **B** / **Y** |
| 倒车 / 氮气加速（NOS） | **L** / **R** |
| 向后看 | 按下右摇杆（R3） |
| 暂停 | **+**（加号键） |
| 返回 GT4R 额外菜单（切盘 / 改钱 / Mod / 语言） | **-**（减号键 / Select，标题页或地图页） |

---

## 从源码构建与自行打包一体化大 NSP

本仓库提供完整的开源构建链路与多盘去重重组工具：

```bash
# 1. 克隆仓库并拉取 engine/gt3r 子模块 (v0.9.6)
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. 应用 Switch Wave 16 60 FPS + GT4T + Spec II 引擎补丁到 engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch

# 3. 交叉编译 Switch 版 gt4r (ELF + NRO)
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

如需用自己合法提取的多张 PS2 光盘制作一体化大 NSP：
```powershell
# 1. 编译 PC 版 gt4tool 后，解包并跨盘 SHA-256 去重多张 ISO 到 RomFS 目录
gt4tool repack-discs ./romfs/discs `
  01_GT4_CN.gt4d="GT4 CN"=gt4.iso `
  02_GT4_SpecII_PSP.gt4d="GT4 Spec II"=spec2.iso `
  03_GT4_Prologue_CN.gt4d="GT4 Prologue"=prologue.iso

# 2. （可选）将高清贴图包打包为单个索引文件 replacements.gt4tpk
gt4tool pack-texmod ./mods/gt4_retexture ./romfs/mods/gt4_retexture

# 3. 使用 64 位 hacbrewpack 打包为标准 3-NCA 一体化大 NSP（需本地自备 prod.keys）
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchNsp.ps1 `
  -Out GT4-Revisited-Switch-v0.2.1-AllInOne.nsp `
  -RomfsDir ./romfs
```

---

## 致谢与版权说明

- 上游原项目：[matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- 工具链与底层库：[devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Switch 移植、Wave 16 60 FPS 优化、Spec II 兼容、多盘去重重组与 NSP 打包维护：**[ArakiW](https://github.com/ArakiW)**

> Gran Turismo 4 及其所有商标、车辆、赛道与音频资产著作权均归 Sony Interactive Entertainment 及 Polyphony Digital 所有。本项目为纯开源引擎重制移植研究，免费分享，禁止任何形式的商业倒卖。

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
