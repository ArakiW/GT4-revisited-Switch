# GT4 Revisited → Nintendo Switch

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cold%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)

**简体中文** | [English](README_EN.md) | [Upstream README](README_UPSTREAM.md)

将《跑车浪漫旅 4》（Gran Turismo 4）C++ 原生重制引擎 **GT4 Revisited `v0.5.0`**（底层共享引擎 `gt3r v0.12.0`）移植并深度优化至 **Nintendo Switch**，支持全程稳定 **60 FPS**、**内置 GameBanana Mod 浏览器**、**RetroAchievements 复古成就（休闲模式）**、**GT 模式战役编辑器与 32 车锦标赛**、**Lua 赛中覆盖层插件与车辆声浪编辑器**、**Switch 原生在线联机（含房主自选发车顺位）/ 2P 60 帧同屏分屏**、**《GT4》国行简体中文 / 《GT4 Spec II》+ PSP 车 / 《GT4 序章》 / 可选独立 DLC3《摩托浪漫旅》& DLC4《GT3 A-Spec》**、**FAT32 原生多包架构（全部严格 `< 4 GiB`）**以及 **4 语种菜单**。

> **免责声明**：本仓库及 GitHub Releases **仅包含开源引擎移植层、Switch 60 FPS 优化代码、多盘去重重组工具（`gt4tool repack-discs` / `pack-texmod`）、原生 DLC 打包脚本与不含游戏数据的纯程序本体（`gt4r.nsp` / `gt4r.nro`）**，**不包含任何 PlayStation 2 游戏光盘镜像（`.iso` / `.chd` / `.gt4d`）、高清贴图包、版权资产、主机密钥或官方 SDK 文件**。游戏数据须由玩家自行提取自合法拥有的原版光盘。上游原项目文档见 [README_UPSTREAM.md](README_UPSTREAM.md)。

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-red)
![Version](https://img.shields.io/badge/upstream-v0.5.0%20(gt3r%200.12.0)-blue)
![FPS](https://img.shields.io/badge/performance-Locked%2060%20FPS-brightgreen)
![Online](https://img.shields.io/badge/online-Switch%20LAN%20%26%20Cross--Play-teal)
![FAT32](https://img.shields.io/badge/FAT32-Native%203xNSP%20%3C4GiB-blueviolet)
![Graphics](https://img.shields.io/badge/graphics-SDL3%20%2F%20OpenGL%20ES%203.2%20Mesa-orange)
![Repo](https://img.shields.io/badge/repo-source%20only-brightgreen)

---

## v0.5.0-switch-r1 核心特性一览

| 功能特性 | 状态与说明 |
|---|---|
| **★ 全新大版本：同步上游 `GT4 Revisited v0.5.0` + `gt3r v0.12.0` · Switch 原生 HTTPS (`libcurl` + Horizon OS `ssl`) 内置 GameBanana Mod 浏览器 & RetroAchievements 复古成就 · GT 模式战役编辑器 · 32 车锦标赛 · Lua 5.5.1 赛中覆盖层 (`v0.5.0-switch-r1`，最新)** | ✅ 在 100% 保留全部 Switch 60 FPS 优化（Tegra X1 Vol30/31 通道与 `order.ld` 380 KiB 热路径、双人 60 帧同屏、DLC1~DLC4《摩托浪漫旅》/《GT3 A-Spec》、16:9 宽屏菜单、3D HD 震动与四语零缺字）的基础上，完整升级至上游 **`v0.5.0` (`7f7b9cb7`) / `gt3r v0.12.0` (`4826f36a`)**：<br>• **Switch 原生 HTTPS 客户端（`switch-curl` + Horizon OS 原生 `ssl` 服务）**：直接接入内置 **GameBanana Mod 浏览器**（无需拔卡插电脑，主机端直接浏览、检索并一键下载安装赛道/车辆/轮毂/涂装/贴图/覆盖层 Mod）与 **RetroAchievements 复古成就（休闲模式 / Casual Mode）**（支持外置原版 `.iso`/`.chd` 自动识别进度与解锁提示；内置 `.gt4d` 去重光盘自动安全跳过防崩溃）。<br>• **GT 模式战役编辑器（Campaign Creator）**：首页新增「生涯模式编辑器」，可视化自定义专属 GT 模式赛事大厅、品牌车行与生涯进度，支持导出与游玩自制生涯包。<br>• **32 车自定义锦标赛 + 独立轮胎磨损 / 燃油消耗倍率**：自定义单人赛与锦标赛最高支持 32 车同场，可独立调节胎耗与油耗倍数。<br>• **Lua 5.5.1 赛中覆盖层插件 & 车辆声浪编辑器**：原生链接 Lua 5.5.1 支持自定义赛中遥测 HUD 覆盖层 Mod，并开放车辆引擎/排气声浪调校。<br>• **在线联机升级（0.5.x）**：联机大厅支持房主直接选择发车顺位，保留 Switch 原生公网中继与局域网跨平台互通。<br>• **根治《摩托浪漫旅》开场 CG 爆音 & 分片读盘加固**：修复 `movie_tracks.cpp` 仅比对轨道号末字节导致 `opening.pss`/`openingW.pss` 中的 `FF 90 00 00`（`DAPX` 环绕声二进制流）混入 `FF A1 00 00`（PS-ADPCM）引发严重爆音的根因（实测 7,041 处削顶杂音归零，roughness `0.86 → 0.044`），并将 Switch 视频音频预缓冲扩至 `0.50 s`；同时加固 `File::read_at` 遇读盘异常自动重开重试并输出精确分片路径与 `errno`。<br>• **v0.5.0 全部新增界面 100% 四语汉化（简/繁/日/英，0 缺字）**：完整翻译 GameBanana Mod 浏览器界面与全部分类标签、Mod 设置编辑器、RetroAchievements 复古成就界面与实时状态映射、GT 模式战役编辑器 5 大模块、车辆声浪编辑器、联机发车顺位与车手详情、赛事单场对手/积分配置，并扩充内置 `NotoSansCJK-Subset.otf`（6,485 字）实测四语零缺字。<br>• **老用户无缝升级**：仅需覆盖安装新的 **`01_GT4R_v0.5.0_Base.nsp`**，`02 DLC1` / `03 DLC2` / `04 DLC3` / `05 DLC4` 与所有现有存档 100% 兼容无需重下！ |
| **★ 重大升级：可选《摩托浪漫旅》DLC3（含联机）+《GT3 A-Spec》DLC4 统一宿主 + Tegra X1 GPU/CPU/L1I 深度优化 + `SDL_switchaudio` 死锁根治 (`v0.4.1-switch-r6`)** | ✅ 在保留全套 GT4 本体与联机/双人分屏功能的基础上，合入四大底层与扩展升级（实机 13+ 分钟 / 45,720 帧实测稳锁 **100% 720p 60.0 FPS**，单帧 CPU 耗时仅 **`2.19–3.05 ms`**）：<br>• **可选《摩托浪漫旅》DLC3（`0100673400049003`，含联机对战）&《GT3 A-Spec》DLC4（`0100673400049004`，统一引擎宿主直启）**：全新 `Pack-Gt4SwitchExtraDiscDlc.ps1` 支持将额外光盘打包为独立 `< 4 GiB` AddOnContent DLC；不装不影响 GT4 本体游玩，已装亦可随时单独卸载。<br>• **Tegra X1 Mesa/Nouveau & GLES 3.2 底层优化**：接入 `narrow_waits=2`（`0x369` 保 ICache）、`light_cache`（`armDCacheClean`）、4× GPFIFO（`2048→8192`）、`KickoffPb` 重试、`nvGpuChannelGetErrorInfo` 故障诊断、`short_copies` 256 KiB UBO 环（减少 `96.5%+` UBO 孤立重建）、`skip_last_copy` GammaPass 直写 FB0、`swap_copies` 与 `GT4R_DUAL_CONTROL=1` / `GT4R_SCISSOR_1X1=1` 剖析器。<br>• **GCC 16.1 红线开关 + `order.ld` 380 KiB 热路径聚簇 + Horizon OS 核隔离**：全量（含 `libSDL3.a`）启用 `-mearly-ra=none -mno-outline-atomics -fno-math-errno`；定制链接脚本将 60 Hz 热函数跨度从 `30.2 MiB` 压缩至 `.crt0` 后连续 **`380 KiB`**；后台工作线程固定优先级 `0x30` + Cores 1 & 2（为 Core 0 主循环清道且绝不碰 Core 3）。<br>• **根治上游 `SDL_switchaudio.c` 隐蔽死锁**：将 `audrenWaitFrame()` 从持锁的 `SWITCHAUDIO_PlayDevice` 迁至无锁 `SWITCHAUDIO_WaitDevice` 并改判 `Free/Done` 即刻退出，彻底根除加载/休眠卡顿 `>21 ms` 时音频线程持锁死循环导致主线程在 `SDL_ResumeAudioDevice` 永久卡死的隐患。 |
| **★ 热修：修复 Switch 双人手柄配对强制进入 1P 模式 & 单边横握 Joy-Con 摇杆轴/SL·SR 修复 (`v0.4.1-switch-r5`)** | ✅ 修复 `switch_open_2p_controller_applet()` 中误设 `enable_single_mode = 1`（libnx/Horizon OS 下会覆盖 `player_count_min/max = 2` 并强行锁死 1P 配对）的问题，改为 `enable_single_mode = 0` + 横握模式声明，确保系统 2P 配对弹窗正确显示 **1P + 2P** 双槽位并支持单边 Joy-Con `SL+SR` 配对；同步修复单边横握 Joy-Con 模拟摇杆旋转轴（左柄 `-y` / 右柄 `+y`）与物理按键/SL·SR 直读，并在主菜单「按键控制」顶部新增 **1P / 2P 玩家切换**、系统配对快捷入口与真实 Switch 手柄连接状态显示。 |
| **★ 全新：全三盘 & Mod 通用「双人同屏对战 (60 FPS 分屏优化 + 单边横握 Joy-Con)」(`v0.4.1-switch-r4`)** | ✅ 首页「快速比赛」下方新增全盘通用入口 **「双人同屏对战 / 2P Split-screen」**，**GT4 国行中文版、Spec II（含 PSP 车型 Mod）、GT4 序章（Prologue）及所有外部 Mod 赛道/车辆** 均可一键双人同屏开跑：<br>• **v0.4.1 双栏双人设置页**：支持自由选赛道（带路线图预览）、圈数、上下/左右分屏切换、**0–4 台 AI 对手同场（最多 6 车）+ 难度调节**、1P/2P 自由选车/换漆/AT·MT，并自动保存 `[split_race]` 配置。<br>• **Switch 专属「60 帧分屏优化」档（仅分屏生效，单人原画质 0 影响）**：自动关闭第 3/4 后视镜 3D 视口、湿地反射 Pass、远处广告牌/太阳光晕/次级投影，1P/2P 共享环境反射立方体贴图（4 帧轮询），收紧远裁剪与 LOD，并将分屏期间动态分辨率下限放宽至 `55%`（掌机起始 `70%` / 上限 `85%`，底座 `85%` / `100%`；单人保持 `75%` 下限）。Switch ARM64（Citron GLES3）实测：筑波 2P CPU `-23%` / GPU `-24%`（`5.16–5.79 ms`），SS5 夜间 2P + 4 AI（6 车）CPU `-22%` / GPU `-28%`（`7.91–8.51 ms`），大峡谷拉力 2P 稳态 `9.30–9.69 ms`，全程稳锁 **60 FPS**！<br>• **GT4 序章原生分屏 HUD & 4 语兜底结算**：为原版无分屏仪表的 Prologue 自动启用轻量原生 1P/2P HUD 与 4 语暂停/赛果页，双人全部冲线（或首位冲线后 15 秒）才弹出结算。<br>• **Switch 双手柄系统配对 + 单边横握 Joy-Con 即插即玩**：同步补全 2P 默认 Switch 驾驶键位，设置页内置一键呼出系统原装 2P 手柄配对弹窗（`hidLaShowControllerSupportForSystem`），拆下一对 Joy-Con 横握即可直接模拟摇杆转向 + 按钮油门/刹车/换挡开跑，双 Pro / 第三方无线手柄同样支持独立双马达 HD 震动。 |
| **★ 热修：彻底修复原版 GT4（及全版本 ISO）内置存档修改器闪退 (`v0.4.1-switch-r3`)** | ✅ 修复 `v0.4.1-switch-r1` 四语横屏菜单重构在 `screen_save_editor.cpp` 引入的空指针回归（`Row::cross_hint` 默认 `nullptr` 直接构造 `std::string` 触发 `std::logic_error` 导致打开任意存档即刻闪退）；同步加固 `std::localtime` 空指针检查、选择器越界保护与车库数量四语显示。已在 Switch ARM64 (`gt4r.nro`) 与 PC 端实测完整读取、切换 8 个标签、修改金钱、新增车辆与自动备份保存，全程零闪退。 |
| **★ 热修：彻底修复保养厂（GT Auto 换机油 / 洗车 / 入场）技师出场严重卡死 + 全场景骨骼蒙皮优化 (`v0.4.1-switch-r2`)** | ✅ 裁剪车身阴影模型中携带的 20~40 张未引用车身贴图，并将 `shadowOpacity` / `bottomShadow` 改为运行时 `DrawItem::alpha` 缩放（0 GPU 重建、0 显存纹理数组反复上传），同时为保养厂技师、维修站 6 名技师、驾照考官与车手启用 `BoundSkin::pose_flat()` 原地顶点缓冲更新与 `Mot1` 二分查找（$O(\log N)$）；Switch 实测保养厂 / 换机油帧时从 **85.97 ms 暴降至 5~10 ms（约 9× 提速）**，全程满帧流畅！ |
| **★ 上游 `GT4 Revisited v0.4.1` + `gt3r v0.11.1` 全量合并 · Switch 原生在线联机/局域网跨平台对战 · 最高 32 车离线发车 · 全新横屏双栏菜单 (`v0.4.1-switch-r1`)** | ✅ 在 100% 保留全部 Switch 60 FPS CPU 优化（全链路 32 车安全审计通过）、方案 B 16:9 宽屏菜单、`.gt4d` 三盘去重包、DLC1/DLC2、3D HD 震动与四语零缺字的基础上，迎来重大版本升级：<br>• **全新 — Nintendo Switch 原生在线对战与局域网跨平台联机**：底层接入 libnx `socketInitializeDefault()` / `nifm` IPv4 与子网广播，正式支持 **Switch ↔ Switch / PC / Android 跨平台 6 车在线联机对战**！支持默认公网中继服务器（`gt3r.gameversions.com:47631`）、免服务器局域网自动发现/直连，或自建 `tools/gt3r-relay` 中继；支持房间码输入与 Protocol 8 大厅在线下载 Mod 赛道与轮毂（⚠️ **大气层破解机联机安全提示**：连接 Wi-Fi 联机前请务必确认已开启 **Atmosphère DNS MITM / Exosphere** 屏蔽任天堂官方服务器！）<br>• **同步上游 `GT4 Revisited v0.4.1`（`2be85efd`）+ `gt3r v0.11.1`（`91905059`）**：全面重制 **横屏双栏菜单界面**（主界面、车辆图鉴、选车/选赛道、存档管理、设置侧栏，原生适配手柄与触屏）、快速比赛与赛事编辑器支持 **最高 32 车同场离线竞速**（含多页赛果显示）、赛中暂停页直接支持 `SUSPEND` 中途挂起保存/续赛、新增 **帧率目标（Frame Rate Target：`30` / `60` / `无限制`，Switch 默认 `60`）**，以及上游随机比赛卡死修复、车轮动态模糊与 Spec II 多项修复<br>• **全部新增横屏 UI 100% 四语（简体 / 繁體 / 日本語 / English）汉化**：完整覆盖 `gt4r` 与 `gt3r` 全部 `v0.4.0`/`v0.4.1` 新页面、弹窗与主界面「界面语言」快捷项；老用户升级（`v0.2.1` / `v0.2.2` / `v0.3.0`）**仅需覆盖安装新的 `01_GT4R_v0.4.1_Base.nsp`**，`02 DLC1` 与 `03 DLC2` 无需重下！ |
| **⓪ 上游 `GT4 Revisited v0.3.0` + `gt3r v0.10.0` 全量合并 · 全赛道 CPU 深度优化（大峡谷拉力 Switch 实测 **7.25×** 提速）· 308 条新增四语文本 · 震动强度滑块 (`v0.3.0-switch-r1`)** | ✅ 在保留全部 Switch 独占特性（Wave 16 60 FPS、16:9 宽屏菜单、`.gt4d` 三盘重组、DLC1/DLC2、四语额外菜单、Switch 3D HD 震动）的前提下，一次完成上游大版本升级与全赛道 CPU 瓶颈根治：<br>• **全赛道 CPU 深度优化（Citron GLES3 实测）**：`grandcanyon`（大峡谷拉力）每帧 CPU 工作均值 **27.62 → 3.81 ms（-86.2%，7.25×）**，其中场景动画同步 `anim.sync` **22.15 → 0.02 ms**；绘制调用 `grandcanyon` 383 → 191、`paris_rally` 601 → 310、`route5` 590 → 424、`icerace` 528 → 173、`assisi` 458 → 172、`tsukuba` 479 → 224。核心手段：动画人群/观众改为 **GPU 顶点变形（`MorphPalette`）+ 多层模型独立拆分 + 按视图惰性生成动画**、跑道 `Runway` 墙面/三角形空间索引、`Session` 每步零分配（`scratch` 缓冲 + 2 车起并行 `SimPool`）、`RaceSound` 位置缓冲复用、音频线程固定到 Core 2 并在多步帧延后混音；上述 **全部优化经合并后复测 `draw call`/`anim.sync` 与合并前 100% 一致**<br>• **同步上游 `GT4 Revisited v0.3.0`（`ecdaa204`）+ `gt3r v0.10.0`（`4afe5303`）**：上游官方 **Spec II / Online Test（`SCUS_974.36`）完整实现**（取代本分支 r5 版自制钩子，并保留 Switch `.gt4d` 三盘包的 Spec II 自动识别）、重构 **在线对战大厅（CPU 车、车辆规则、轮胎限制、赛车调校、驾驶辅助）**、Mod 涂装/轮毂/赛事、跑道垂直簇碰撞 `cluster_at()`、`Rumble strength` 震动强度、鼠标转向、Spec II 声明页等（Switch 默认关闭 `GT3R_SHADER_MODS`）<br>• **新增 308 条四语文本（简体 / 繁體 / 日本語 / English）**：在线大厅、车辆规则、Spec II 声明、暂停菜单、控制设置等全部 `v0.3.0` 新界面 **100% 四语翻译**<br>• **`Rumble strength`（震动强度）真正作用于 Switch 3D HD 震动**：游戏内震动强度滑块（0–200%）现在线性缩放 Joy-Con / Pro 手柄的左右双马达 HD 震动幅度；Plan B 16:9 宽屏菜单同步覆盖上游新增的奖品车轮盘（`PrizeRoulette`） |
| **① 全三张光盘 16:9 宽屏菜单背景 / 世界地图 / 真 16:9 3D 展厅舞台 + 居中不变形 2D UI (`r3`)** | ✅ 采用原生重制级 **16:9 宽屏菜单方案（方案 B）**，彻底告别 Spec II / GT4 国行 / GT4 序章菜单两侧黑边，同时保持全部 2D 按钮、文字、图标、车标与弹窗 1:1 居中不变形、触屏与光标命中区域 100% 精准：<br>• **真 16:9 3D 展厅舞台与车标**：`MenuCars` 与 `MenuModels` 视锥数学级扩展至完整 16:9，选车/车行/赛后奖品车舞台及地面反射/阴影铺满全屏零变形<br>• **真 16:9 GT 生涯世界地图与拍照地图**：`ScrollWindow` / `PhotoMapWindow` 横向裁切放宽至全屏，直接展现原版世界地图左右两侧完整区域<br>• **全屏循环背景视频 & 棋盘格 & 车厂/照片背景智能无缝延展**：主标题福特 GT / 模式选择 / 赛道分类 / 纽北赛道预览等循环背景视频以 1:1 等比全屏铺满；语言选择 / 设置页棋盘格纹理自动识别周期无缝平铺（零横条纹）；车厂选择侧栏、二手车与 4S 店实拍图自动匹配平滑延展或柔和虚化侧翼；同步适配转场、加载页与赛前淡出过渡<br>• **实时可切开关**：新增 **`设置 → 画面显示 → 菜单画面比例`**（默认 **`16:9 宽屏（推荐）`**，随时可切回 **`4:3 原版`**，四语全翻译且 0 缺字） |
| **② Switch 视角向右偏移根治 + 上游最新 `v0.2.2`（中途挂起比赛/动态模糊/屋顶视角/自定义天气）+ 额外菜单 100% 四语全量汉化 (`r2`)** | ✅ 针对实机反馈与上游最新提交完成三项核心升级：<br>• **彻底修复 Switch 比赛视角自动向右偏移 / 甩头**：移除 `switch_race_bindings()` 中误绑定的 `RY = pad.lefty` 与 `RX = pad.rightx`（此前左摇杆转向稍向下偏或右摇杆控制油门/刹车时，会触发后视/环视偏移）；并内置 **旧版 `sdmc:/switch/gt4r/config.ini` 自动迁移**，老用户升级覆盖安装无需删配置或重设键位即可直接根治！<br>• **同步上游最新 `GT4 Revisited v0.2.2`（`8dc1a403`）与 `gt3r`（`0f3e7432`）**：新增 **比赛中途挂起与随时续赛（Suspend & Resume）**（比赛中按 `+` 暂停 → 退出 → **挂起并退出**，随时在主菜单或地图一键恢复，支持耐力赛/锦标赛中途存档）、**驾驶动态模糊**、**自定义赛道天气系统**、**设置 → 关于**、**Mod 轮毂赛中/动态模糊贴图与轮圈高光钳制**、**自定义视角新增车顶（Roof）挂点**、**回放基准性能剖析** 与 **异步卸载 Mod**，同时 100% 保留 Switch Wave 16 60 FPS 与 Spec II 全部特性<br>• **全部额外 UI 与引擎共享界面 100% 四语全量翻译 + 0 缺字**：补齐 **存档修改器、快速比赛、车辆选择器、车辆图鉴、赛事编辑器、在线对战大厅、回放时间轴、视频导出、自定义视角编辑器、屏幕键盘、文件浏览器、模型查看器、触控编辑器、中途挂起比赛、系统设置（含全部动态选项）** 等所有界面与弹窗的 **简体中文 / 繁體中文 / 日本語 / English** 四语翻译；扩充内置 `NotoSansCJK-Subset.otf`（6,473 字），实测全部界面 **0 遗漏、0 缺字** |
| **② 同步上游 `v0.2.2`（引擎 `gt3r v0.9.7`）叠加 Wave 16 稳锁 60 FPS (`r1`)** | ✅ 完整合并上游 **`GT4 Revisited v0.2.2` + `gt3r v0.9.7`** 全部新功能、渲染加速与百余项修复，并 100% 保留 Switch 全部独占增强：<br>• **移动/瓦片 GPU 渲染再提速（叠加 Wave 16）**：Switch 默认启用 **四分之一分辨率离屏胎烟**（筑波雨战等赛道显著提速）、**单采样环境立方体 + 预放置（零重复变换）**、**不透明贴图自动晋升零 `discard` Early-Z 管线**、**湿滑路面视锥跳过**、**菜单展车轻量反射** 与 **异步菜单/音乐/结算加载**（选车切页告别卡顿），5 号高速夜赛（SSR5）6 车满编 + 高清贴图包依然稳锁 60 FPS<br>• **回放拖拽变速 & 自由拍照 & 离合器/H 档**：回放中按 **`-`（Select）** 调出进度条支持 **暂停、ZL/ZR 逐帧步进、L/R 快退快进、B 键 0.25x–4x 变速与触屏拖拽**；**R3** 一键切换 GT4 原版拍照暂停与自由拍照模式；新增手动挡 **离合器踏板与 1–7/R 挡位映射**<br>• **赛事、维修站与系统体验大修**：新增 **维修站俯拍镜头 / 触屏按钮 / B-Spec 完整进站展示**、**逆行警告标志**、**驾驶任务 25–34 倒计时**、**B-Spec 比赛监视器显示最新圈速**、**锦标赛读档保留原对手/配色**、**自定义赛事拓展至全部赛馆（含限时赛与轮胎/马力/车重/车长/国家限制）**、**Switch 内置文件浏览器直通 `sdmc:/switch/gt4r/`**、**安全自顶向下切盘退出** 与 **崩溃飞行记录仪** |
| **② 全三张光盘 + Switch UI 零缺字彻底体检与修复** | ✅ 对全部 3 张内置光盘（国行原版 `SCCS-60002`、Spec II 繁简中文+PSP 车辆 MOD `SCUS-97436`、序章中文配音版 `SCAJ-20066`）的所有 `rtext/*.rt2`、`projects/*/*/rtext.rt2`、`description/*.gpb`、`textdata/`、`specdb/`、`.adc`、`.mproject`、`.strb` 及 Switch 附加 UI 完成全量逐字审计并彻底根治所有遗留缺字：<br>• **内置 `NotoSansCJK-Subset.otf` 作为 KNJI 字库终极兜底渲染器**：凡是光盘全部 `.kf` 文件均未收录的汉字（如 Spec II 简体中文 `FR` 画面设置中的「宽**萤**幕(16：9)」及未来任意汉化 Mod 缺字），运行时按原版 `22×22` 比例与 8 邻域描边/无描边双色板自动光栅化补全并缓存至 GPU 图集，0 帧率开销<br>• **修复 `< U+0300` 符号漏查 CJK 字库**：`text_layout.cpp` 在拉丁 `.fnt` 缺失字符时追加回退至 `st.kanji`，修复 Spec II 繁体中文 `US` 中的「`ˇ`（`U+02C7`）」等符号变空白<br>• **修复《GT4 序章》赛中 HUD 中文提示全空白**：`PrologueHud::draw_message()` 路由至 `text_wide()` 居中渲染并为 `PrologueHud` 补全 `big5.kf + unicode.kf`（8,473 字）多表合并，恢复全部 **28 条繁体中文** / **22 条日文**赛中提示<br>• **多表色板隔离 + UTF-8 安全省略号截断 + Switch 四语 UI 100% 零缺字** |
| **② Spec II 购车 / 车名 / 按钮裁切 + 震动 + 原版字库 + 熄屏变糊四项实机痛点修复 (`r6`)** | ✅ 根据 Switch 实机深度测试反馈，一次根治四大核心问题：<br>• **Spec II（PSP 车辆 MOD）车名不显示 & 无法购车 & 按钮裁切彻底修复**：修复 Adhoc 虚拟机 `LIST_ASSIGN` 标量解包导致 `[res, debug_free] = BuyCarDialog::open(...)` 恒为 `nil` 从而全车无法购买的致命 Bug；修复 Spec II 简体中文（`FR`）因 `specdb/` 缺少 `CAR_NAME_french` 导致所有车辆名称空白与色表缺失（自动回退至完整 `CAR_NAME_american`，含全部 PSP 移植超跑）；补齐 GT4 Online / Spec II（`SCUS_974.36`）的 `packable` / `pack_children` / `pack_type_x/y` / `inner_pad_*` 布局规则，彻底消除 `BuyCarDialog` 底部「取消 / 购入」按钮被裁切的问题<br>• **按键油门 / 刹车不再无差别持续震动**：移除了 Switch 3D HD 震动中混入的原版连续油门/刹车底座震动，并抬高颠簸、ABS 与打滑死区，使平整柏油路正常按按键加速/巡航时手柄保持安静，仅在**压路肩、砂石草地、真实颠簸、急弯侧滑、重刹 ABS 脉冲、重度烧胎打滑、换挡顿挫、红线断油与方向性碰撞**时输出清晰立体的 3D 触感<br>• **原版 GT4 国行 & Spec II 缺字全量根治**：`KanjiFont` 升级为**按字形多表自动回退链**（`cn_menu.kf → cn_race.kf → tw_menu.kf → tw_race.kf → unicode.kf → big5.kf`），并同步应用于菜单、赛中 HUD 与附加界面；GT4 国行 `rtext/CN.rt2` 原先缺失的 **261 个汉字**（存档/设置/快速赛/B-Spec 等）降至 **0 缺字**<br>• **Switch 熄屏唤醒后画面与高清贴图不再变糊**：修复动态分辨率在 Switch 熄屏唤醒后因 Tegra 频率爬坡暴跌至 60%（432p）并锁死低上限长达 6 分钟的问题（唤醒即时恢复 100% + 5 秒防抖缓冲，下限提升至 75%）；同时为 `replacements.gt4tpk` 缓存句柄新增失效自动重开与唤醒自动校验/重挂载 `dlc1:/`、`dlc2:/` 机制，熄屏休眠再久也能保持锐利高清 |
| **② GT4 Spec II 全特性 C++ 原生实现 + `SCUS_974.36` 深度适配 (`r5`)** | ✅ **彻底解除 PS2 MIPS 汇编钩子限制！** 将 Spec II 全部补丁与 `SCUS_974.36`（Online Public Beta）底层结构差异完整重写为原生 C++ 实现：<br>• **全部 Spec II 视角与镜头**：原生支持 **引擎盖（Bonnet 6）、Spec II 车顶（Roof 7）、驾驶舱/车内（Interior 18）、抬高追尾（Raised 20）、GT3 宽松追尾（Loose Chase）** 及 Spec II 镜头防俯仰晃动补丁<br>• **Spec II 原生表盘模式 + 设置持久化**：`Options → Spec II Settings` 完整生效（含 **Default / Always Analog / Always Digital** 仪表模式、视角开关、随机化器、全局 ASM/TCS 等），原生读写 `entrance_addr` 并写入 PS2 真实存档偏移 `0x39C6C`（与 PCSX2 存档互通）<br>• **Spec II 音效大修与直齿变速箱音量**：自动加载重制排气库 `carsound/exh0..3/{id}`，支持 **变速箱啸叫音量 4 档（Off / Low / Med / High）**，完整解析 `SCUS_974.36` 增益/回火/麦克风/64 字节参数表<br>• **全部玩法/物理/回放扩展**：支持 **自定义圈数覆盖（`overrideLaps`）**、**跨组别 AI（`toggleMultiCategoryAI`）**、**线性扳机灵敏度（`toggleTriggerSensitivity`）**、**性能指数（`getPerformanceIndex`）**、**`SCUS_974.36` 弯道物理表（去油门锁死）** 及 **Spec II Dive Replay 电影级回放镜头**<br>• **全库模型 0 缺陷审计**：新增 `gt4tool model-audit`，全量校验 Spec II **4,867 文件 / 914 台车 / 911 车手**（含 350Z Roadster、F2007 等）与 GT4 国行 **4,477 文件 / 784 台车** 全部 **0 异常** |
| **② Spec II 敞篷/F1 车手与维修站技师炸模彻底修复 (`r4`)** | ✅ 逆向补齐 **GT4 Spec II (`SCUS_974.36`)** 独有的 **PS2 VU0-DMA `0xFD` 压缩骨骼蒙皮格式**（`V3-16` 顶点 + `V3-8` 法线 + `V4-5` RGB5A1 权重 + `V3-8` 无符号骨骼索引），彻底根治 **Ferrari F2007、Formula GT、350Z Roadster 等敞篷跑车、老爷车及维修站/GT Auto 技师** 炸裂三角面问题 |
| **③ Spec II 完整经典表盘恢复 + 赛中仪表盘实时开关 (`r3`)** | ✅ 完整逆向补齐 **GT4 Spec II (`SCUS_974.36`)** 的 9 张 HUD 布局与转速/时速表盘指针表，恢复原汁原味的 GT4 经典双圆形机械表盘、挡位、G 值表、指示灯、后视镜与小地图；同时在 **`设置 → 视角与回放 → 赛中仪表盘`** 提供四语实时开关，可在 **完整表盘（默认）** 与 **极简底栏（清爽单行 HUD）** 之间随时切换（**比赛中按 `+` 暂停即时生效**） |
| **④ Switch 原生 3D 立体声 HD 震动 + 无线 / 第三方手柄热插拔** | ✅ 彻底重构 `sdl3-nx` Switch 手柄与震动驱动：启用掌机/双 Joy-Con/Pro 手柄双线性马达（左右独立低频 + 高频双通道）真 **3D HD 震动**，基于 GT4 实时物理逐帧合成**左右独立路肩搓板、单侧减震颠簸、草地/砂石非铺装纹理、轮胎侧滑、ABS 脉冲、加速打滑、换挡顿挫、红线断油与碰撞方位冲击**；扩展支持官方 Pro、第三方蓝牙/USB 手柄、GameCube 手柄及通过 **Atmosphère MissionControl / sys-con** 无线/有线连接的 **PS5 DualSense / PS4 / Xbox** 手柄（热插拔不弹系统中断弹窗，并自动转发双马达震动；注：Switch 系统层与 MissionControl 不开放索尼 PS5 扳机自适应阻尼马达，仅 PC 版支持） |
| **⑤ Spec II 昵称输入卡死 & 简体中文缺字彻底根治** | ✅ 修复切换《GT4 Spec II》首次建档进入 `NAME ENTRY` 时因 Switch 文本输入锁死手柄导致按键失灵 + Adhoc 虚拟机数组字符串下标回退 `<stub (array)...>` 的双重 Bug；同时将简/繁中文赛中字体切换至 Spec II 内置 **2,836 字全量简繁合一字库**（`cn_menu.kf` / `tw_menu.kf`），彻底修复《GT4 国行》与《GT4 Spec II》B-Spec / 赛中 HUD（如「行驶步调 / 超车 / 进入维修站 / 变更视点 / 选择车辆 / 比赛监视器 / 画面显示 / 自我步调」）大面积缺字问题 |
| **⑥ FAT32 免电脑直装原生三包（`Base + DLC1 + DLC2`）** | ✅ 彻底告别旧版散落 ISO、零碎散图与电脑切分 `+A` 归档位！新增 `gt4tool repack-discs`、`gt4tool pack-texmod` 与 `Pack-Gt4SwitchDlc.ps1`：将三张完整光盘跨盘 SHA-256 去重重组，并拆分为 **3 个独立标准 `< 4 GiB` `.nsp`（1 个本体 + 2 个官方 `AllOnLaunch` AddOnContent DLC）**。纯 Switch 端直接下载后用 DBI / Tinfoil / Awoo / Goldleaf **不限顺序直接安装**，桌面仅显示 **1 个图标**；漏装 DLC1 时自动弹出四语防呆提醒不闪退！ |
| **⑦ 《GT4 Spec II》（繁简中文 + PSP 车辆 MOD）完整原生支持** | ✅ 完整支持 `SCUS_974.36`（Spec II）的全部特性与结构：`ADCH007` 音频容器、直读主程序 ELF、`.mproject` 放宽校验、脚本 `Module::element`/`Module[nil]`、`carsound/exh0..3` 重制排气、全部 12 项 Spec II 脚本钩子、完整经典表盘、Dive 回放、VU0-DMA `0xFD` 骨骼蒙皮与 **MDLS/GTM1 无符号 `0x08` 跳转 Bug 根治**（全库 **914 台车 / 4,867 模型文件 100% 审计通过**，含法拉利 F2007 / 恩佐 / 布加迪威龙 / 马自达风籁 Furai / 科尔维特 ZR1 C6 等 PSP 移植车型）。进游戏选 **US = 繁体中文**，**FR = 简体中文** |
| **⑧ Wave 16 Switch Tegra X1 / Mesa GLES 60 FPS 深度优化** | ✅ 完整保留 16 轮 Switch Tegra X1 / Mesa 20.1 GLES 底层优化（Early-Z `no_discard`、GPU 顶点变形、2D 纹理数组合批、材质调色板 UBO、动态 CLUT 桶、`prepare_encode()` 批处理及 GLES 深度预通道 `tex_array` 步长修复），叠加 `gt3r v0.9.7` 瓦片 GPU 优化，**5 号高速夜赛（SSR5）6 车满编 + 高清贴图包实测稳锁 60 FPS** |
| **⑨ 额外菜单四语实时切换 + 单文件 33ms 高清贴图 + NSP 防崩溃加固** | ✅ 标题页或世界地图按 **`-`（减号键 / Select）** 进入 **GT4R 额外菜单**，实时切换 **简体中文 / 繁體中文 / 日本語 / English** 并一键热切内置三盘；15,763 张高清赛道贴图打包为单一 `replacements.gt4tpk`（开机 **33 ms** 加载）拆作可选 **DLC2**；桌面 NSP 关闭录像缓冲（`VideoCapture = 0`）、主线程栈 **4 MiB**、独占完整 **3.28 GB** 内存，内置 4K 超采样 1080p《由 ArakiW 敬献》启动封面 |

---

## 安装指南（两种使用方式任选）

### 方式一：原生 FAT32 三包直装架构（自制三合一包 / 零散落 ISO / 免电脑拆分）

通过官方 Horizon OS **AddOnContent（`AllOnLaunch`）** 机制，整套三盘 + 高清包拆分为 3 个严格 `< 4 GiB` 的标准 `.nsp`（总计仅约 **8.38 GiB**，无需电脑切分、无需 `+A` 归档位、无需放任何 ISO 到 SD 卡）：

| 序号 | 包名（示例） | Title ID | 约占体积 | 类型 | 说明 |
|---|---|---|---|---|---|
| 01 | `01_GT4R_v0.5.0_Base.nsp` | `0100673400048000` | ~3.39 GiB | **必装本体** | 主程序（v0.5.0 / gt3r v0.12.0，内置 GameBanana Mod 浏览、RetroAchievements、战役编辑器、Lua 覆盖层、房主发车顺位联机、GT4/TT/GT3 统一启动与 60 FPS 优化）+ 三盘 `.gt4d` 索引 + 去重数据池前半（`pool.00`、`pool.01`） |
| 02 | `02_GT4R_v0.2.1_DataPack_DLC1.nsp` | `0100673400049001` | ~3.40 GiB | **必装数据 DLC1** | 去重数据池后半（`pool.02`、`pool.03`），装完即完整解锁全部 3 张光盘（老用户无需重下） |
| 03 | `03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp` | `0100673400049002` | ~1.60 GiB | **可选高清 DLC2** | 15,763 张赛道高清贴图合一包（`replacements.gt4tpk`），空间紧张可不装，随时补装（老用户无需重下） |
| 04 | `04_GT4R_TouristTrophy_DLC3.nsp` | `0100673400049003` | ~2.63 GiB | **可选扩展 DLC3** | 《摩托浪漫旅 Tourist Trophy》（含联机支持），不装不影响本体，随时可单独安装或卸载 |
| 05 | `05_GT4R_GT3_ASpec_DLC4.nsp` | `0100673400049004` | ~3.62 GiB | **可选扩展 DLC4** | 《跑车浪漫旅 3 A-Spec》（统一引擎宿主直启），不装不影响本体，随时可单独安装或卸载 |

- **安装步骤**：无论 **FAT32** 还是 **exFAT**，直接把 2 个必装包（或全部 3 个包）拷入 SD 卡或直接在 Switch 端下载，使用 **DBI / Tinfoil / Awoo / Goldleaf** **不限安装顺序**依次安装即可，Switch 主界面仅显示 **1 个图标**！
- **存档继承**：所有存档、`config.ini` 与日志均保存在 `sdmc:/switch/gt4r/`，老版本升级覆盖安装直接继承存档，SD 卡中旧的散落 ISO 与散图目录可直接清空！

### 方式二：GitHub Release 纯开源程序版（自备光盘 ISO / CHD）

如果你是从本仓库 **[Releases](https://github.com/ArakiW/GT4-revisited-Switch/releases)** 下载的不含游戏数据的纯程序版（`gt4r.nsp` / `gt4r.nro`）：
1. 安装 `gt4r.nsp` 到 Switch 主界面（推荐，独占完整 3.28 GB 内存），或将 `gt4r.nro` 放到 `sdmc:/switch/gt4r/gt4r.nro` 并通过**按住 R 键进游戏**（Title Override）启动。
2. 将你自己合法提取的 PS2 光盘镜像（`.iso`、`.chd` 或 FAT32 分卷文件夹 `gt4.iso/00, 01`）与 `config.ini` 放入 **`sdmc:/switch/gt4r/`**，启动后程序会自动扫描目录并可随时在「光盘与存档」中切换。

> ⚠️ **固件与签名提示**：在 Switch 主界面启动自制未签名 `.nsp` 需在 **Atmosphère + 对应固件版本的 `sys-patch` / sigpatches** 环境下运行。

---

## 游戏内切换语言、三张光盘与高清画质包

1. **打开 GT4R 额外菜单**：在游戏标题页或 GT 生涯世界地图画面，按手柄上的 **减号键（`-` / Select）**（掌机模式也可直接触摸左下角 **`GT4R menu`**）。
2. **四语实时切换**：在 **`设置 → 光盘与存档`** 顶部 **`菜单语言 / Language`** 随时切换 **简体中文 / 繁體中文 / 日本語 / English**（即时生效并自动保存）。
3. **三盘免重启热切**：在 **`光盘与存档`** 中选中任意光盘按 **A** 即可直接热切：
   - **跑车浪漫旅 4（简中原版）**：完整国行官方简体中文正式版（`SCCS-60002`）
   - **GT4 Spec II（繁简中文+PSP车辆MOD）**：进游戏后选 **US = 繁体中文**，**FR = 简体中文**，内置 836 台车与大批 PSP 经典超跑
   - **跑车浪漫旅 4 序章（中文配音教程）**：官方 46 关全程普通话教练语音驾驶学院（`SCAJ-20066`）
4. **开关高清赛道贴图包**：安装 DLC2（或将贴图包放在 `sdmc:/switch/gt4r/mods/`）后，在 **`设置 → 画质包/Mod`** 一键启用或关闭 `GT4 Retexture v3.0.4 (Switch 60FPS Tracks)`。
5. **切换赛中仪表盘风格（完整表盘 / 极简底栏）**：在 **`设置 → 视角与回放 → 比赛视角 → 赛中仪表盘`** 中可随时切换 **完整表盘**（原版经典模拟表盘，Spec II 现已完整支持）或 **极简底栏**（干净单行 HUD），比赛中按 `+` 暂停进设置也能即时生效！
6. **切换菜单宽屏比例（16:9 宽屏 / 4:3 原版）**：默认开启 **`16:9 宽屏（推荐）`**（全三盘菜单背景、世界地图、循环背景视频与 3D 展厅舞台铺满全屏，2D UI 居中不变形），也可在 **`设置 → 画面显示 → 菜单画面比例`** 随时切回经典 **`4:3 原版`**。

---

## 手柄默认按键（Pro 手柄 / 双 Joy-Con）

| 操作 | 按键 |
|---|---|
| 转向 | 左摇杆 左右 / 十字键 |
| 油门 / 刹车 | 右摇杆 上推 / 下拉（线性），或 **ZR** / **ZL** |
| 升档 / 降档 | **A** / **X** |
| 手刹 / 切换视角 | **B** / **Y** |
| 倒车 / 氮气加速（NOS） | **L** / **R** |
| 向后看 | 按下右摇杆（R3） |
| 暂停 / 跳过过场与解说 | **+**（加号键） |
| 返回 GT4R 额外菜单（切盘 / 语言 / Mod / 改钱） | **-**（减号键 / Select，标题页或地图页） |

---

## 从源码构建与自行打包 FAT32 原生多包（Base + DLC1~DLC4）

```bash
# 1. 克隆仓库并拉取 engine/gt3r 子模块 (v0.12.0)
git clone --recursive https://github.com/ArakiW/GT4-revisited-Switch.git
cd GT4-revisited-Switch

# 2. 应用 Switch Wave 16 60 FPS + HD Rumble + GT4D/GT4T + DLC1~DLC4 + Vol 30/31 引擎补丁到 engine/gt3r
git -C engine/gt3r apply ../../switch/patches/gt3r-switch-60fps.patch
#    （如自行编译 sdl3-nx，同步应用 switch/patches/sdl3-nx-hd-rumble.patch 以启用 3D HD 震动、无线热插拔、音频防死锁与文本输入防锁死）

# 3. 交叉编译 Switch 版 gt4r (ELF + NRO)
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=switch/cmake/switch-aarch64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/sdl3-switch-install \
  -DGT3R_FETCH_SDL=OFF -DGT3R_GLES=ON \
  -DGT4R_BUILD_TOOLS=OFF -DGT4R_BUILD_TESTS=OFF
cmake --build build-switch --parallel
```

如需用自己合法提取的多张 PS2 光盘打包 **FAT32 原生多包（全部 `< 4 GiB`）**（需本地自备 `prod.keys`）：

```powershell
# 1. 编译 PC 版 gt4tool 后，将多张 ISO 解包并按 SHA-256 跨盘去重（自动生成 .gt4d 与 <1.9 GiB 的 pool.00..03）
gt4tool repack-discs ./staging/discs `
  01_GT4_CN.gt4d="GT4 CN"=gt4.iso `
  02_GT4_SpecII_PSP.gt4d="GT4 Spec II"=spec2.iso `
  03_GT4_Prologue_CN.gt4d="GT4 Prologue"=prologue.iso

# 2. （可选）将高清赛道贴图包打包为单文件 replacements.gt4tpk
gt4tool pack-texmod ./mods/gt4_retexture ./staging/dlc2_romfs/mods/gt4_retexture

# 3. 按 < 4 GiB 切分 RomFS 目录：
#    - base_romfs/discs/: 放入全部 *.gt4d + pool.00 + pool.01
#    - dlc1_romfs/discs/: 放入 pool.02 + pool.03
#    - dlc2_romfs/mods/:  放入打包好的 replacements.gt4tpk 贴图包目录

# 4. 打包 01 本体 Base NSP（AddOnContentBaseId=0x0100673400049000, AllOnLaunch）
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchNsp.ps1 `
  -Out 01_GT4R_v0.4.1_Base.nsp -RomfsDir ./staging/base_romfs

# 5. 打包 02 核心数据包 DLC1（TitleId=0100673400049001）
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchDlc.ps1 `
  -RomfsDir ./staging/dlc1_romfs -Out 02_GT4R_v0.2.1_DataPack_DLC1.nsp -TitleId 0100673400049001

# 6. （可选）打包 03 高清赛道贴图包 DLC2（TitleId=0100673400049002）
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchDlc.ps1 `
  -RomfsDir ./staging/dlc2_romfs -Out 03_GT4R_v0.2.1_HD_Tracks_DLC2.nsp -TitleId 0100673400049002

# 7. （可选）打包 04 摩托浪漫旅 DLC3（0100673400049003）或 05 GT3 A-Spec DLC4（0100673400049004）
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchExtraDiscDlc.ps1 `
  -Game TT -DiscImage ./tourist_trophy.iso -Keyset ./prod.keys
powershell -ExecutionPolicy Bypass -File switch/tools/Pack-Gt4SwitchExtraDiscDlc.ps1 `
  -Game GT3 -DiscImage ./gt3_aspec.iso -Keyset ./prod.keys
```

> 仅需打包不含游戏数据的纯程序桌面 NSP 时，省略 `-RomfsDir` 参数直接运行 `Pack-Gt4SwitchNsp.ps1` 即可。

---

## 致谢与版权说明

- 上游原项目：[matt-pulsipher/GT4-revisited](https://github.com/matt-pulsipher/GT4-revisited) & [matt-pulsipher/GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited)
- 工具链与底层库：[devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / [SDL3](https://libsdl.org/) / [Mesa](https://mesa3d.org/)
- Switch 移植、Wave 16 60 FPS 优化、Spec II 兼容、多盘去重重组与 FAT32 原生三包 DLC 打包维护：**[ArakiW](https://github.com/ArakiW)**

> Gran Turismo 4 及其所有商标、车辆、赛道与音频资产著作权均归 Sony Interactive Entertainment 及 Polyphony Digital 所有。本项目为纯开源引擎重制移植研究，免费分享，禁止任何形式的商业倒卖。

[![Ko-fi](https://img.shields.io/badge/Ko--fi-请我喝冰可乐%20%7C%20Buy%20me%20a%20Cola-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/arakiw)
