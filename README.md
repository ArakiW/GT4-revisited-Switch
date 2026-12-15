# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cold%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

**简体中文** | [English](README_EN.md) | [Upstream README](README_UPSTREAM.md)

将《跑车浪漫旅 4》（Gran Turismo 4）C++ 原生重制引擎 **GT4 Revisited** 移植并深度优化至 **Nintendo Switch**，实现全程稳定 **60 FPS**、完整**简体中文正式版**、**《GT4 序章》官方中文配音教学盘热切换**、**v3.0.4 高清贴图包 Switch 专用优化支持**、**内置改钱/存档编辑**以及 **Switch 主菜单桌面 NSP 直装**。

> **免责声明**：本仓库**仅包含开源移植层与 Switch 优化源码**，**不包含任何 PlayStation 2 游戏光盘镜像（`.iso` / `.chd`）、版权资产、主机密钥或官方 SDK 文件**。游戏内容须由玩家自行提取自合法拥有的原版光盘。上游原项目文档见 [README_UPSTREAM.md](README_UPSTREAM.md)。

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Language](https://img.shields.io/badge/language-C%2B%2B20-blue)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## 核心特性一览

| 功能特性 | 状态与说明 |
|---|---|
| **Wave 16 全程 60 FPS 深度优化** | ✅ 针对 Switch Tegra X1 / Mesa 20.1 完成 16 轮 GPU/CPU 管线优化（GLES 合批、动画模型预计算、路灯遮挡优化、湿地反射与车身环境反射错峰、动态分辨率防抖），包括最吃性能的 **5 号高速夜赛（SSR5）6 车满编稳锁 60 FPS** |
| **原生 Switch 主菜单 NSP 直装（r3 稳定性加固）** | ✅ 标准 3-NCA 可安装 **`gt4r.nsp`**（Title ID `0x0100673400048000`），关闭录像缓冲（`VideoCapture=0`）、主线程栈扩容至 **4 MiB**、全部后台工作线程栈扩容至 **1 MiB**（彻底避免 `128 KB` 默认线程栈溢出），并通过全量 ELF SVC/SAC 门禁校验，直享完整 3.28 GB 应用内存（同时提供 `gt4r.nro`） |
| **原生 FAT32 / exFAT 双格式通用（支持分卷 ISO 直读）** | ✅ 引擎底层 `gt3r::File` 原生支持跨分卷透明随机读取：直接支持 **`gt4.iso.00` + `gt4.iso.01`**（单文件均 ≤ 3.00 GiB）、**`gt4.iso/00` + `01` 分卷目录**（无需 Archive 位）以及 exFAT 单文件 `gt4.iso` / `.chd`，**零解压开销、100% 原速加载** |
| **1080p 超采样启动封面内置绑定** | ✅ 4K 超采样渲染的 1920×1080《由 ArakiW 敬献》高清启动封面直接编译进程序本体（`kSplashPng[]`），无法外部误删或关闭 |
| **完整简体中文版 GT4 支持** | ✅ 完美运行《跑车浪漫旅 4》国行简体中文正式版（`SCCS-60002 v1.00`），菜单、车库、赛事、驾照与存档全中文化 |
| **《GT4 序章》官方中文配音教学盘双碟热切** | ✅ 完整支持《GT4 序章》官方中文语音版（`prologue.iso` / `SCAJ-20066`），内置 46 关全程中文配音驾驶学院教程，游戏内 **`Discs...`** 一键免重启切换！ |
| **v3.0.4 高清贴图包 Switch 专用优化兼容** | ✅ 支持在 `sdmc:/switch/gt4r/mods/` 挂载高清赛道贴图包（经 DDS→PNG 转换、天空盒分辨率修复及 256+ 桶对齐后，SSR5 等赛道依然稳锁 60.0 FPS） |
| **内置存档修改器（Save Editor）** | ✅ 无需电脑导出，Switch 主菜单内直接修改 Cr. 金币、车库与驾照进度，自动保留原存档备份 |
| **统一单目录管理 & 四语种额外菜单（r4 新增）** | ✅ 程序、配置、双光盘、存档、高画质 Mod 统一集中在 `sdmc:/switch/gt4r/`；GT4R 额外菜单与选盘界面现已内置 **English / 简体中文 / 繁體中文 / 日本語** 四语实时切换（开机自动跟随 Switch 系统语言），并**自动扫描目录内任意文件名**的 `.iso` / `.chd` / FAT32 分卷（放入繁中序章等任意镜像后，在「光盘切换」中立即可见！） |

---

## 快速安装指南

### 1. 下载程序
前往 [Releases](https://github.com/ArakiW/GT4-revisited-Switch/releases/latest) 下载：
- **`gt4r.nsp`**（推荐：Switch 主菜单桌面直装版）
- **`gt4r.nro`**（备选：Homebrew Menu 启动版）
- **`config.ini`** & **`args.txt`**（已调校好的 Switch 60 FPS 默认配置）

### 2. 准备 SD 卡目录（完美兼容 **FAT32** 与 **exFAT**！）
> **FAT32 友好支持（v0.1.5-switch-r2 新增）**：《GT4》完整光盘镜像 `gt4.iso` 约为 5.73 GB，超过了 FAT32 的 4 GB 单文件上限。现在程序已原生支持**多卷分段 ISO 直读**，**FAT32 与 exFAT 均可零开销满速运行**：
> - **FAT32 用户（推荐）**：将 `gt4.iso` 按 3 GB（`3,221,225,472` 字节）或 4 GB 拆分为并列的 **`gt4.iso.00` + `gt4.iso.01`**（或放入 **`gt4.iso/00` + `01`** 文件夹，无需设置 Archive 归档属性），`config.ini` 保持 `gt4.iso` 即可自动拼接读取！
> - **exFAT 用户**：直接放单个完整的 `gt4.iso`，或直接沿用 `gt4.iso.00` + `gt4.iso.01` 分卷（两格式通用）。
> - **自动扫描**：即使没有拷贝 `config.ini`，Switch 首次启动也会自动识别 `sdmc:/switch/gt4r/` 内的 `gt4.iso`（含分卷）或 `prologue.iso`。

将自备的光盘镜像与配置文件统一放入 SD 卡的 `sdmc:/switch/gt4r/` 目录：

```text
sdmc:/
└── switch/
    └── gt4r/
        ├── gt4r.nsp                  # 桌面安装包（可用 DBI / Tinfoil / Awoo 安装）
        ├── gt4r.nro                  # Homebrew Menu 备选程序
        ├── gt4r.nacp                 # Homebrew Menu 元数据
        ├── config.ini                # Switch 60 FPS 推荐配置与双盘列表
        ├── args.txt                  # 可选启动参数（默认留空）
        ├── gt4.iso.00 + gt4.iso.01   # FAT32 分卷（每卷 ≤ 3 GB，FAT32/exFAT 通用）
        │   （或 exFAT 单文件 gt4.iso / 分卷目录 gt4.iso/00+01）
        ├── prologue.iso              # 自备《GT4 序章》官方中文语音教学版（1.87 GB，SCAJ-20066）
        └── mods/                     # （可选）高清贴图包目录
```

### 3. 安装并启动
- **NSP 方式（推荐）**：用 DBI / Tinfoil / Awoo 安装 `gt4r.nsp`，返回 Switch 主菜单直接点击 **GT4 Revisited** 图标即可游玩。
  > ⚠️ **安装提示**：自制未签名 `.nsp` 需在 **Atmosphère + 最新 sigpatches / sys-patch** 环境下运行。如主菜单提示无法启动软件，请先确认系统已安装对应固件版本的 `sys-patch` / `sigpatches`（或按住 **R** 从完整内存 Homebrew Menu 运行 `gt4r.nro`）。
- **NRO 方式**：在 Switch 主菜单**必须按住 R 键打开任意已安装游戏**进入完整内存模式 Homebrew Menu，再选择 **GT4 Revisited** 启动。
  > ⚠️ **切勿直接点相册（Applet 模式，`Program: 010000000000100D`）启动！** 相册模式仅分配 ~350–442 MB 内存，在菜单选模式进入比赛/加载 3D 车库或高清贴图时极易爆内存触发 **`2168-0001`** 报错。`r3` 已内置相册模式检测（自动暂停高清贴图包并在主页显示红字提醒），但仍强烈建议通过 **桌面 `gt4r.nsp`** 或 **按住 R 键进完整内存模式**游玩！

---

## 如何开启《GT4 序章》中文配音教学盘（手把手切换教程）

《GT4 序章》（`prologue.iso`）拥有极其珍贵的**官方全程中文语音驾驶学院**（共 46 关，涵盖起步刹车、弯心走线、油门控制与复杂连续弯，每关均有中文语音教练讲解）。

只要你把 `gt4.iso` 和 `prologue.iso` 都放在 `sdmc:/switch/gt4r/` 中，**游戏内 3 步直接免重启热切**：

1. **回到 GT4R 主界面**：在《GT4》标题画面（或 GT 生涯世界地图画面），按下 Switch 手柄上的 **减号键（`-` / Select）**（掌机模式也可直接点击画面角落的 **`GT4R menu`**）。
2. **进入光盘库**：在 **GT4 REVISITED** 主界面中，用方向键向下选择 **`Discs...`** 并按 **A** 确认。
3. **热切中文语音教学盘**：在 `Discs opened before` 列表中选中 **`prologue.iso`** 按 **A（open）**，系统会自动切换并直接进入《GT4 序章》官方中文语音版！

> 💡 **切回正篇**：想玩回《GT4》正式版时，同样在序章标题画面按 **减号键（`-`）** → **`Discs...`** → 选中 **`gt4.iso`** 按 **A** 即可瞬间切回。`config.ini` 会自动记住你上次玩的光盘。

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
| 返回 GT4R 主菜单（切盘 / 改钱 / Mod） | **-**（减号键 / Select，标题页或地图页） |

---

## 从源码自行构建（Switch）

本仓库包含完整的 Switch 移植源码、工具链文件以及共享引擎 `engine/gt3r` 的 60 FPS 补丁：

```bash
# 1. 克隆仓库并拉取 engine/gt3r 子模块
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. 应用 Switch Wave 16 60 FPS 引擎渲染补丁到 engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch

# 3. 使用 devkitA64 + switch-mesa + SDL3-Switch 交叉编译
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

构建完成后将生成 `build-switch/gt4r`（ELF）与 `build-switch/gt4r.nro`。NSP 打包脚本与元数据模板位于 [`switch/nsp/`](switch/nsp/) 与 [`switch/tools/Pack-Gt4SwitchNsp.ps1`](switch/tools/Pack-Gt4SwitchNsp.ps1)（打包 NSP 需在本地自备合法提取的密钥文件）。

---

## 致谢与版权说明

- 上游原项目：[matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- 工具链与底层库：[devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Switch 移植、Wave 16 60 FPS 性能优化与 NSP 打包维护：**[ArakiW](https://github.com/ArakiW)**

> Gran Turismo 4 及其所有商标、车辆、赛道与音频资产著作权均归 Sony Interactive Entertainment 及 Polyphony Digital 所有。本项目为纯开源引擎重制移植研究，免费分享，禁止任何形式的商业倒卖。

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
