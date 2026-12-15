GT4 Revisited（《跑车浪漫旅 4 / GT赛车4》Nintendo Switch 原生移植版 · 60 FPS 优化发布版）
=============================================================================================
开源主页与源码：https://github.com/ArakiW/GT4-revisited-Switch

【一、支持两种启动方式（推荐安装 NSP 直启，r3 稳定性全面加固）】
1. 方式 A：安装桌面 NSP（强烈推荐）
   - 使用 DBI / Tinfoil / Awoo Installer 安装 `gt4r.nsp`。
   - `r3` 已关闭 NSP 录像占用（VideoCapture=0）、将主线程栈扩容至 4 MiB、所有后台工作线程栈扩容至 1 MiB，
     并移除应用禁用系统调用与补齐服务权限；安装后直接从主菜单点开即可独享完整 3.28 GB 应用内存。
   - 游戏光盘镜像与存档统一放在 SD 卡 `sdmc:/switch/gt4r/` 目录中（与 NRO 完全共用同一目录）。
   - ※ 温馨提示：安装运行自制未签名 `.nsp` 需要 Atmosphère 搭配最新 **sigpatches / sys-patch**。
     如未打签名补丁导致桌面无法启动，请更新 `sys-patch` / `sigpatches`，或改用方式 B 运行 `gt4r.nro`。

2. 方式 B：通过 Homebrew Menu 运行 NRO（切勿直接点相册！）
   - 将整个 `switch/gt4r/` 文件夹拷贝至 Switch SD 卡的 `switch/` 目录下。
   - 在 Switch 上**按住 R 键打开任意已安装游戏**进入完整内存模式 Homebrew Menu，选择 `GT4 Revisited` 启动。
   - ※ 切勿直接点相册（Applet 模式，`Program: 010000000000100D`）启动，相册模式仅约 400 MB 内存，
     在游戏菜单选模式时极易触发 `2168-0001` 报错！

【二、SD 卡目录结构（统一单目录，FAT32 & exFAT 全兼容！）】
本版（v0.1.5-switch-r2）已内置多卷分段 ISO 透明直读，**无需压缩解压、零性能损耗、无需设置 Archive 位**！
全部文件单卷均 ≤ 3.00 GiB，直接复制到 **FAT32** 或 **exFAT** SD 卡均可直接运行：
- 支持并列分卷：`gt4.iso.00` (3.00 GiB) + `gt4.iso.01` (2.34 GiB)（FAT32 / exFAT 通用推荐）
- 支持分卷目录：`gt4.iso/00` + `01`（无需 Archive 位）
- 支持完整单文件：exFAT 下的完整 `gt4.iso` / `prologue.iso` / `.chd`

拷贝完成后，SD 卡上的路径如下：
    sdmc:/switch/gt4r/gt4r.nsp            Switch 主菜单可安装桌面 NSP（含内置启动封面与图标）
    sdmc:/switch/gt4r/gt4r.nro            Homebrew Menu 可执行程序（与 NSP 同源构建）
    sdmc:/switch/gt4r/gt4r.nacp           Homebrew Menu 元数据
    sdmc:/switch/gt4r/config.ini          Switch 60 FPS 优化默认配置与双盘快捷列表
    sdmc:/switch/gt4r/args.txt            可选启动参数文件（默认留空，自动记忆上次光盘）
    sdmc:/switch/gt4r/gt4.iso.00 / .01    《GT赛车4》官方简体中文正式版 FAT32 分卷（或单文件 gt4.iso）
    sdmc:/switch/gt4r/prologue.iso        《GT赛车4 序章》官方中文语音教学版（1.87 GB，SCAJ-20066）
    sdmc:/switch/gt4r/mods/               （可选）Switch 60 FPS 优化版 v3.0.4 高清贴图包

【三、重磅特点：如何切换到《GT4 序章》中文配音教学盘（prologue.iso）】
除了完整的《GT赛车4》简体中文正式版外，本移植版还完整支持《GT赛车4 序章》官方中文配音版
（`prologue.iso`，内置 46 关全程普通话/国语语音解说驾驶学院课程，非常适合新手学习走线、
刹车点、弯心与重心转移，也极具收藏怀旧价值！）。

无需重启游戏、无需手动改配置，3 步直接热切（r4 起已支持繁中/简中/日语/英语四语菜单与任意文件名自动扫描！）：
  第 1 步：在《GT4》标题界面（或 GT 生涯世界地图画面），按手柄上的 **减号键（- / Select）**
          （掌机模式下也可直接点击标题旁的 **GT4R menu** 按钮），返回 **GT4 REVISITED 主菜单**。
          ※ 在主菜单「界面语言」或「光盘切换 → 菜单语言」中可实时切换 **English / 简体中文 / 繁體中文 / 日本語**。
  第 2 步：在 GT4 REVISITED 主菜单中选择 **`光盘切换...`（Discs...）**，按 **A** 进入光盘库。
          ※ 放到 `sdmc:/switch/gt4r/` 内的**任意文件名**的 `.iso` / `.chd` / FAT32 分卷（包括繁体中文《GT4 序章》`SCAJ-20066`，
            官方中文序章仅发行过繁体中文版，完全支持！）均会自动扫描显示在列表中，无需手动改名或改 config.ini！
  第 3 步：在列表中选中 **`prologue.iso`**（或你自备的序章镜像）按 **A（打开切换）**，
          稍等片刻即可直接热切进入《GT4 序章》中文配音驾驶学院！
  ※ 想切回正篇《GT4》时，同样在序章标题页按 **减号键（-）** → **`Discs...`** → 选中 **`gt4.iso`** 即可秒切回正篇！
  ※ 切换后 `config.ini` 会自动记住你最后使用的光盘，下次开机直接进入。

【四、内置存档修改器（Save Editor）与高画质贴图包】
- 存档修改：在 GT4 REVISITED 主菜单进入 **`Save editor`**，可直接修改 Cr. 金币、车库车辆与全驾照进度（原存档会自动备份）。
- 高清画质包：将 Switch 60 FPS 专用优化版 `gt4_retexture_v3_0_4_switch_tracks` 放入
  `sdmc:/switch/gt4r/mods/` 目录，在 GT4 REVISITED 主菜单进入 **`Mods`** 勾选启用即可享受清晰度翻倍且全程 60 FPS 的赛道贴图。

【五、手柄操作说明（Pro 手柄 / 双 Joy-Con 合体）】
- 转向：左摇杆 左右（线性）
- 油门：右摇杆 向上推（线性），或 ZR（全油门）
- 刹车：右摇杆 向下推（线性），或 ZL（全刹车）
- 升档 / 降档：A / X
- 手刹：B
- 切换视角：Y
- 向后看：按下右摇杆（R3）
- 倒车：L
- 氮气加速（Nitrous）：R
- 暂停：+
- 返回 GT4R 主菜单（标题页 / 世界地图）：-（减号键 / Select）
- 菜单确认 / 返回：A / Y（十字键移动）

【六、Switch 60 FPS 默认优化参数（config.ini）】
已针对 Switch 实机与 5 号高速夜赛（SSR5）等重载赛道完成 Wave 16 渲染管线深度优化：
    msaa = 1                   关闭 4x MSAA，节省显存带宽
    anisotropy = 2             2x 各向异性过滤
    showroom_wheels = off      赛道高速轮毂模型
    dynamic_resolution = on    Mesa 20.1 感知自适应动态分辨率（余裕时保持原生 100%，重载稳锁 60 FPS）
    wet_road_interval = 2      湿地路面反射隔帧更新（与环境反射错峰）
    env_cube_faces = 1         车身环境反射每帧更新 1 面
- 如需排查真机帧率或异常日志，请查看 `sdmc:/switch/gt4r/gt4r.log`（比赛中每 10 秒自动输出 Switch 性能摘要）。
