<p align="right">
  <a href="README.md">English</a> | <b>简体中文</b> | <a href="README.zh_TW.md">繁體中文</a>
</p>

# 《战国BASARA 真田幸村传》原生移植版 (macOS & Windows)

**`Basara-Yukimura-den-Win&Mac-Port` · v1.2.0**

> 本项目为 PS4 版《战国BASARA 真田幸村传》（繁中版 `CUSA04918` / 日版 `CUSA04243`）的原生桌面端移植启动器与运行时整合发行版，同时提供 **macOS Apple Silicon 原生 Metal 版** 与 **Windows x86-64 原生 Vulkan 版**。
>
> **免责声明**：本项目**不包含任何受版权保护的游戏文件、固件、密钥或 DLC 数据**。运行游戏需要您自行准备合法提取并解密的 PS4 正版游戏数据目录。

---

## 目录

- [支持的游戏版本](#支持的游戏版本)
- [主要特性](#主要特性)
- [系统与硬件配置要求](#系统与硬件配置要求)
- [快速开始](#快速开始)
- [游戏内快捷键](#游戏内快捷键)
- [作弊功能说明](#作弊功能说明)
- [补丁 / 更新管理（支持 `.pkg`）](#补丁--更新管理支持-pkg-英文化补丁与-mod)
- [DLC 管理说明](#dlc-管理说明)
- [日志、截图与数据目录](#日志截图与数据目录)
- [常见问题 (FAQ)](#常见问题-faq)
- [开源协议与致谢](#开源协议与致谢)

---

## 支持的游戏版本

macOS 版与 Windows 版均在**同一个启动器内原生双版本支持**，通过读取所选目录中的 `sce_sys/param.sfo` 自动识别版本，存档、配置、作弊与 DLC 均按版本严格隔离，互不干扰：

| 版本代号 (Title ID) | 区域与游戏内语言 | 版本号 | macOS 支持 | Windows 支持 |
| :--- | :--- | :--- | :---: | :---: |
| **`CUSA04918`** | 港台亚版（繁体中文） | `01.00` | ✅ 内置独立重编译核心 | ✅ 自动构建本地映像 |
| **`CUSA04243`** | 日本版（日语） | `01.00` | ✅ 内置独立重编译核心 | ✅ 自动构建本地映像 |

> 提示：本作繁中版（`CUSA04918`）与日版（`CUSA04243`）在 PS4 上各自仅内置单一游戏语言，切换目录时启动器会自动匹配对应的游戏语言与核心。

---

## 主要特性

- **100% 原生界面（零 Python / Electron 依赖）**
  - macOS 版采用纯原生 **Cocoa / AppKit** 界面（`Sengoku Basara Sanada Yukimura-den Mac`）；Windows 版采用纯原生 **Win32 C++** 界面（`Sengoku Basara Sanada Yukimura-den Win`），绿色解压即用。
  - 启动器界面完整支持 **简体中文 / 繁體中文 / English** 三语切换，双击始终先进入启动器设置页。
- **双平台原生图形与音频引擎**
  - **macOS**：Apple Silicon ARM64 静态重编译（AOT）+ 原生 **Metal** 渲染 + **MetalFX** 超分辨率 + 原生 CoreAudio / NGS2 音频引擎。
  - **Windows**：x86-64 原生执行 + **Vulkan 1.3** 渲染核心 + **FSR 1 / RCAS** 锐化 + SDL3 / LibAtrac9 音频引擎。
- **丰富的画质与性能预设**
  - 内置三档硬件预设：**低配流畅（8GB 内存 / 核显）**、**均衡推荐（1080p 原生）**、**高配极致（2K / 高画质）** 及 **自定义**。
  - 支持窗口化 / 无边框窗口化 / 全屏、多种内部分辨率（最高 4K 2160p）、各向异性过滤（2× ~ 16×）、垂直同步、低内存优化模式、左上角性能监控面板（Metal HUD / FPS 面板）。
  - Windows 版支持解锁帧率上限（60 / 90 / 120 / 144 / 165 / 240 FPS / 无限制）。
- **完整的输入与手柄支持**
  - 支持键盘/鼠标可视化自定义按键映射（支持左/右 Shift、Ctrl、Alt、鼠标键），即改即生效。
  - 原生支持主流手柄（DualSense / DualShock 4 / Xbox / Switch Pro），Windows 版附带通用手柄映射工具。
- **内置作弊、DLC 管理与游戏内截图**
  - 按 `CUSA04918` / `CUSA04243` 独立管理内置作弊（Windows 版额外支持导入第三方 GoldHEN `.json` 金手指）与解包 DLC。
  - 支持游戏内快捷键无损 PNG 截图，并在启动器内提供「运行日志」「音频日志」「截图与捕获」「存档目录」「应用数据目录」五大一键直达入口。

---

## 系统与硬件配置要求

### macOS 版（Apple Silicon）

| 项目 | 最低配置 | 推荐配置 |
| :--- | :--- | :--- |
| **系统版本** | macOS 13.0 Ventura 及以上 | macOS 14.0 Sonoma / 15.0 Sequoia 及以上 |
| **芯片** | Apple M1（全系 Apple Silicon） | Apple M1 Pro / M2 / M3 / M4 及以上 |
| **内存** | 8 GB 统一内存（建议选「低配流畅」+ 勾选「低内存优化」） | 16 GB 及以上统一内存 |
| **图形接口** | Apple Metal（原生支持） | Apple Metal + MetalFX |
| **存储空间** | 约 12 GB 可用空间（单版本游戏本体约 11 GB + 启动器约 250 MB；同时存放双版本需约 24 GB） | 15 GB 以上 SSD 固态硬盘 |

> 注：macOS 版仅支持 Apple Silicon（ARM64）芯片，不支持 Intel Mac。

### Windows 版（x86-64）

| 项目 | 最低配置 | 推荐配置 |
| :--- | :--- | :--- |
| **操作系统** | Windows 10 (1903+) 64 位 | Windows 10 (22H2) / Windows 11 64 位 |
| **处理器 (CPU)** | 64 位处理器，须支持 **AVX / BMI1 / MOVBE / LZCNT / F16C**<br>（Intel 第 4 代 Haswell 2013+ / AMD Ryzen 全系及以上） | Intel 第 8 代 Core i5 / AMD Ryzen 5 3600 及以上 |
| **显卡 (GPU)** | 支持 **Vulkan 1.3** 的独显或核显（须更新至最新官方驱动）<br>如 GTX 1050 / RX 560 / Intel Xe / Radeon 680M | GTX 1660 / RTX 2060 / RX 5600 XT 及以上（4 GB+ 显存） |
| **内存 (RAM)** | **8 GB**（请确保开启 Windows 虚拟内存，并选用「低配流畅」预设） | **16 GB** 及以上（2K / 4K 建议 16 GB+） |
| **存储空间** | 约 12 GB 可用空间（单版本游戏本体约 11 GB + 启动器与本地缓存约 300 MB；同时存放双版本需约 24 GB） | 15 GB 以上 SSD 固态硬盘 |

---

## 快速开始

### 准备工作
请先前往本仓库 [Releases](../../releases) 下载对应平台的 `v1.2.0` 安装包，并准备好合法提取的 PS4 解包游戏目录（繁中版 `CUSA04918` 或日版 `CUSA04243`），目录内应包含：
- `eboot.bin`
- `sce_sys/param.sfo`
- `sce_module/libc.prx`（及其他 `.prx`）
- `nativePS4/`（游戏资源文件）

### macOS 版使用步骤
1. 双击打开 `Basara-Yukimura-den-Mac-v1.2.0.dmg`，将 **`戰國BASARA 真田幸村傳.app` 拖入「应用程序」(Applications) 文件夹**。
2. 若首次双击时系统提示“无法验证开发者”或“已损坏”，请打开终端执行以下命令解除隔离属性：
   ```bash
   xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
   ```
3. 在「应用程序」中双击打开 `.app` 启动器界面，点击游戏目录右侧的 **「选择目录…」**，指向您的 `CUSA04918` 或 `CUSA04243` 目录。
   - 选定目录后，启动器会自动识别版本并切换对应的游戏语言（`繁體中文` / `日本語`）。
4. 按您的设备选择画质预设、窗口模式、分辨率或自定义按键映射，点击 **「启动游戏」** 即可。

### Windows 版使用步骤
1. 将 `Basara-Yukimura-den-Win-v1.2.0.zip` 解压到任意无特殊权限限制的目录（无需安装 Python 或额外运行库）。
2. 双击 **`戰國BASARA 真田幸村傳.exe`** 打开原生 Windows 启动器设置界面。
3. 点击 **「选择目录…」** 指向您的 `CUSA04918` 或 `CUSA04243` 目录（也可直接将游戏文件夹放到程序旁的 `game\` 目录中自动识别）。
4. 确认显卡驱动支持 Vulkan 1.3，按需调整预设、分辨率、帧率与按键映射后，点击 **「启动游戏」**。
   - 首次启动（或切换 `CUSA04918` / `CUSA04243` 时）会在 1 秒内自动生成本地链接映像，后续直接秒开。

---

## 游戏内快捷键

| 功能 | macOS 版快捷键 | Windows 版快捷键 |
| :--- | :--- | :--- |
| **打开游戏内设置菜单** | `⌘,` 或按住 `Option` 键（启动时） | `Insert` 键 或 手柄 `R3 + L2` |
| **打开按键映射编辑器** | `⌘K` | 启动器「按键映射…」 |
| **游戏内无损 PNG 截图** | `F12` 或 `⌘⇧S`（或菜单栏「截取游戏画面」） | `F12` |
| **渲染帧诊断捕获** | — | `F11` |
| **退出游戏** | `⌘Q` | 窗口关闭按钮 / `Alt+F4` |

---

## 作弊功能说明

点击启动器中的 **「作弊选项…」** 即可按当前所选游戏版本（`CUSA04918` / `CUSA04243`）独立开关作弊：

### 内置原生作弊（macOS & Windows 双平台支持）
经由两版可执行文件实测定位验证，不修改无关内存，支持同时启用：
1. **武心不减**：受击与倒计时均不会扣除武心槽或降低武心等级（壹 ~ 陸）。
2. **武心 10 倍快速蓄力**：攻击获取武心速度提升至 10 倍，迅速升满至 陸 级。
3. **战极驱动不消耗次数**：发动战极驱动时不消耗驱动次数（Sengoku Drive Stock）。

> - **macOS 版**：支持在启动器或**游戏内按 `⌘,` 实时开关**，立即生效。
> - **Windows 版**：在启动器勾选后会自动编译写入 `out\patches.bin` 并于下次启动生效。

### 外部 GoldHEN `.json` 金手指（仅 Windows 版）
官方 `GoldHEN_Cheat_Repository` 目前尚未收录 `CUSA04918` / `CUSA04243` 的公开 JSON 文件。若您持有第三方社区制作的适用于 `CUSA04918 (01.00)` 或 `CUSA04243 (01.00)` 的标准 GoldHEN `.json` 金手指文件：
1. 在 Windows 启动器点击 **「作弊选项…」** → **「导入 GoldHEN JSON…」**（或手动放入 `user\cheats\CUSA04918\` / `user\cheats\CUSA04243\`）。
2. 启动器会自动校验 `TITLE_ID` 与原始字节，并支持代码洞（Code Cave）自动重定位，勾选对应条目后启动游戏即可生效。

*(注：macOS 版运行静态重编译的 ARM64 代码，因此无法直接加载面向 PS4 x86-64 的外部代码洞 JSON。)*

---

## 补丁 / 更新管理（支持 `.pkg` 英文化补丁与 Mod）

**Windows 版**与 **macOS 版**启动器均内置零依赖的 **PS4 FPKG (`.pkg`) 解包器与非破坏性覆盖挂载引擎**，可直接兼容社区制作的 **PS4 `.pkg` 更新补丁（例如 `CUSA04243` 英文化补丁）**：

1. 在启动器点击 **「补丁/更新…」**，自动进入当前游戏版本（`CUSA04243` / `CUSA04918`）的独立补丁管理窗口。
2. 点击 **「导入 .pkg 补丁…」** 选择 `.pkg` 更新包（或点击 **「导入文件夹…」** 添加已解包的更新目录 / 散装 `nativePS4/` 资源补丁）：
   - 启动器会自动校验 `sce_sys/param.sfo`（`TITLE_ID`、`APP_VER`、`CATEGORY`），原生解密并解压标准 PS4 FPKG / AES-XTS PFS / PFSC 压缩块，提取到按版本隔离的补丁目录：
     - **macOS 默认目录**：`~/Library/Application Support/PS4Recomp/patches/<TITLE_ID>/`
     - **Windows 默认目录**：`Win Port\patches\<TITLE_ID>\`
3. 在列表中可随时勾选启用或禁用任意补丁。启动游戏时采用**非破坏性覆盖层**（macOS 使用零拷贝软链接；Windows 使用 NTFS 目录联接与硬链接），**绝不修改原始游戏本体目录**。
   - **Windows 版**：同时兼容资源替换（`nativePS4/`）与补丁内更新的 `eboot.bin` / `sce_module/*.prx`（自动重新链接生成 `boot-linked.bin`）。
   - **macOS 版**：完整覆盖生效所有游戏资源文件（`nativePS4/` 中的菜单、文本、贴图、字幕等）；因 macOS 运行静态重编译的 ARM64 核心，若补丁改动了 `eboot.bin` 机器码则仅资源部分生效。

---

## DLC 管理说明

> **注意（未测试 DLC）**：DLC 管理与挂载功能依据 PS4 `libSceAppContent` 与 `param.sfo` 规范实现，目前**尚未经过真实 DLC 数据实测**。如在使用过程中遇到加载问题，欢迎在 Issues 中附上运行日志反馈。

点击启动器中的 **「DLC 管理…」**，自动按当前版本（`CUSA04918` / `CUSA04243`）独立管理解包后的 PS4 DLC：

1. 每个 DLC 应为一个独立的解包文件夹，内部包含 `sce_sys/param.sfo`（且 `CATEGORY = ac`、`TITLE_ID` 与当前游戏一致）。
2. 将 DLC 文件夹放入对应版本的默认 DLC 目录（或在「DLC 管理…」中点击「选择目录…」指定自定义目录）：
   - **macOS 默认目录**：`~/Library/Application Support/PS4Recomp/dlc/<TITLE_ID>/`
   - **Windows 默认目录**：`Win Port\dlc\<TITLE_ID>\`
3. 在管理器列表中可查看 **Entitlement ID / DLC 名称 / Content ID / 状态**，并可对每一项 DLC 单独勾选启用或禁用，下次启动游戏生效。

---

## 日志、截图与数据目录

启动器底部提供 5 个一键快捷入口，对应路径如下：

| 启动器按钮 | macOS 版路径 | Windows 版路径 |
| :--- | :--- | :--- |
| **运行日志** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_run.log` | `Win Port\user\run.log` |
| **音频日志** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_audio.log` | `Win Port\user\audio_debug.log` |
| **截图与捕获** | `~/Library/Application Support/PS4Recomp/screenshots/<TITLE_ID>/` | `Win Port\user\screenshots\` |
| **存档目录** | `~/Library/Application Support/PS4Recomp/saves/<游戏名> [<TITLE_ID>]/` | `Win Port\user\savedata\<TITLE_ID>\` |
| **应用数据目录** | `~/Library/Application Support/PS4Recomp/` | `Win Port\user\` |

---

## 常见问题 (FAQ)

### 1. 8 GB 内存电脑闪退或卡顿怎么办？
- **macOS (M1 8GB 等)**：在启动器选择 **「低配流畅」** 预设（720p、关闭 PS4 Pro 模式、开启 **「低内存优化」**）。
- **Windows (8GB RAM)**：请确保 Windows 系统已开启**虚拟内存（分页文件）**，并在启动器选择 **「低配流畅」** 预设（720p + FSR 1 + 低内存优化）。

### 2. Windows 版提示 Vulkan 1.3 不可用或启动闪退？
- 请前往 NVIDIA / AMD / Intel 官网下载并安装最新显卡驱动，确保系统支持 **Vulkan 1.3**。
- 若仍闪退，请点击启动器底部的 **「运行日志」** 查看 `user\run.log` 中的报错信息。

### 3. macOS 版双击提示“已损坏”或无法打开？
- 这是 macOS Gatekeeper 对未公证本地签名应用的默认拦截。请打开终端执行（以放入「应用程序」文件夹为例）：
  ```bash
  xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
  ```
  执行后重新双击即可正常打开。

---

## 开源协议与致谢

本项目底层运行时、重编译器与第三方组件遵循各自开源协议（包括 **GPL-2.0-or-later** / **GPL-3.0** 等），完整协议与组件声明请参见 [LICENSE](LICENSE) 与 [NOTICE.md](NOTICE.md)。

特别鸣谢以下开源项目与社区贡献者：
- **[PS4Recomp](https://github.com/PS4Recomp)** — PS4 ARM64 静态重编译框架与 macOS Metal 运行时基础
- **[razzconnect/basara4-native-pc](https://github.com/razzconnect/basara4-native-pc)** — Windows 原生运行时架构、MT Framework 补丁与 Vulkan 集成参考
- **[shadPS4](https://github.com/shadps4-emu/shadPS4)** / **SpartanPort** — Vulkan 1.3 GPU 渲染核心与着色器重编译器
- **LibAtrac9** / **FFmpeg** / **SDL3** / **FSR-Vulkan** / **Dear ImGui** / **FreeType**
