<p align="right">
  <b>English</b> | <a href="README.zh_CN.md">简体中文</a> | <a href="README.zh_TW.md">繁體中文</a>
</p>

# Sengoku BASARA: Sanada Yukimura-den — Native macOS & Windows Ports

**`Basara-Yukimura-den-Win&Mac-Port` · v1.2.0**

> Native desktop ports and launchers for PlayStation 4 **_Sengoku BASARA: Sanada Yukimura-den_** (Traditional Chinese `CUSA04918` / Japanese `CUSA04243`), providing both a **native macOS Apple Silicon (Metal)** build and a **native Windows x86-64 (Vulkan 1.3)** build.
>
> **Disclaimer**: This project **does NOT include any copyrighted game data, firmware, keys, or DLC files**. You must supply your own legally dumped and decrypted PS4 game directory.

---

## Table of Contents

- [Supported Game Editions](#supported-game-editions)
- [Key Features](#key-features)
- [System Requirements](#system-requirements)
- [Quick Start](#quick-start)
- [In-Game Shortcuts](#in-game-shortcuts)
- [Cheats](#cheats)
- [Patch / Update Management (`.pkg`)](#patch--update-management-pkg-fan-translations--mods)
- [DLC Management](#dlc-management)
- [Logs, Captures & Data Directories](#logs-captures--data-directories)
- [FAQ](#faq)
- [License & Acknowledgements](#license--acknowledgements)

---

## Supported Game Editions

Both the macOS and Windows launchers natively support **both PS4 editions in a single launcher**. The Title ID is detected automatically from `sce_sys/param.sfo`, and saves, settings, cheats, and DLCs are strictly isolated per Title ID:

| Title ID | Region & In-Game Language | Version | macOS Support | Windows Support |
| :--- | :--- | :--- | :---: | :---: |
| **`CUSA04918`** | Asia / HK & TW (Traditional Chinese) | `01.00` | ✅ Bundled AOT core | ✅ Auto-built local image |
| **`CUSA04243`** | Japan (Japanese) | `01.00` | ✅ Bundled AOT core | ✅ Auto-built local image |

> Note: On PS4, `CUSA04918` (Traditional Chinese) and `CUSA04243` (Japanese) each ship with a single in-game language. Switching folders in the launcher automatically selects the matching game language and core.

---

## Key Features

- **100% Pure Native UI (Zero Python / Electron Dependencies)**
  - **macOS**: Pure native **Cocoa / AppKit** UI (`Sengoku Basara Sanada Yukimura-den Mac`).
  - **Windows**: Pure native **Win32 C++** UI (`Sengoku Basara Sanada Yukimura-den Win`), portable zip with zero external runtime installers.
  - Full **English / 简体中文 / 繁體中文** launcher UI switching; double-clicking always opens the settings launcher first.
- **Native Graphics & Audio Backends**
  - **macOS**: Apple Silicon ARM64 static AOT recompilation + native **Metal** renderer + **MetalFX** upscaling + CoreAudio / NGS2 audio engine.
  - **Windows**: Native x86-64 execution + **Vulkan 1.3** video core + **FSR 1 / RCAS** sharpening + SDL3 / LibAtrac9 audio engine.
- **Hardware Presets & Display Tuning**
  - Three built-in hardware presets: **Low / Smooth (8 GB RAM / iGPU)**, **Balanced (1080p Native)**, **High Quality (1440p)**, plus **Custom**.
  - Windowed / Borderless Windowed / Fullscreen modes, internal resolution scaling up to 4K (2160p), Anisotropic Filtering (2×–16×), VSync, Low-Memory Mode, and top-left performance HUD (Metal HUD / FPS HUD).
  - Windows build supports unlocked frame limits (60 / 90 / 120 / 144 / 165 / 240 FPS / Unlimited).
- **Input & Controller Support**
  - Visual keyboard/mouse key-binding editor (supports Left/Right Shift, Ctrl, Alt, and mouse buttons).
  - Native controller support (DualSense / DualShock 4 / Xbox / Switch Pro), plus a standalone gamepad mapper on Windows.
- **Built-in Cheats, DLC Manager & In-Game Screenshots**
  - Per-Title-ID (`CUSA04918` / `CUSA04243`) cheat options (plus third-party GoldHEN `.json` importer on Windows) and unpacked DLC manager.
  - Lossless in-game PNG screenshots plus 5 one-click quick-access buttons in the launcher: **Run Log**, **Audio Log**, **Captures**, **Saves**, and **App Data**.

---

## System Requirements

### macOS (Apple Silicon)

| Component | Minimum | Recommended |
| :--- | :--- | :--- |
| **OS** | macOS 13.0 Ventura or later | macOS 14.0 Sonoma / 15.0 Sequoia or later |
| **Chip** | Apple M1 (any Apple Silicon) | Apple M1 Pro / M2 / M3 / M4 or later |
| **Memory** | 8 GB Unified Memory (use **Low / Smooth** + **Low-Memory Mode**) | 16 GB+ Unified Memory |
| **Graphics** | Apple Metal | Apple Metal + MetalFX |
| **Storage** | ~12 GB free (~11 GB single-edition game data + ~250 MB app; ~24 GB for both editions) | 15 GB+ SSD |

> Note: Apple Silicon (ARM64) only. Intel Macs are not supported.

### Windows (x86-64)

| Component | Minimum | Recommended |
| :--- | :--- | :--- |
| **OS** | Windows 10 (1903+) 64-bit | Windows 10 (22H2) / Windows 11 64-bit |
| **CPU** | 64-bit CPU with **AVX / BMI1 / MOVBE / LZCNT / F16C**<br>(Intel 4th Gen Haswell 2013+ / AMD Ryzen+) | Intel Core i5 8th Gen / AMD Ryzen 5 3600 or better |
| **GPU** | **Vulkan 1.3** capable dGPU or iGPU (latest driver required)<br>e.g. GTX 1050 / RX 560 / Intel Xe / Radeon 680M | GTX 1660 / RTX 2060 / RX 5600 XT or better (4 GB+ VRAM) |
| **Memory** | **8 GB RAM** (enable Windows paging file & use **Low / Smooth** preset) | **16 GB+ RAM** (recommended for 1440p / 4K) |
| **Storage** | ~12 GB free (~11 GB single-edition game data + ~300 MB launcher & cache; ~24 GB for both editions) | 15 GB+ SSD |

---

## Quick Start

### Prerequisites
Download the release archive for your platform from [Releases](../../releases), and prepare your legally dumped & decrypted PS4 game directory (`CUSA04918` or `CUSA04243`) containing:
- `eboot.bin`
- `sce_sys/param.sfo`
- `sce_module/libc.prx` (and accompanying `.prx` modules)
- `nativePS4/`

### macOS Setup
1. Open `Basara-Yukimura-den-Mac-v1.2.0.dmg` and **drag `戰國BASARA 真田幸村傳.app` into the `Applications` folder**.
2. If macOS Gatekeeper warns that the app is damaged or from an unidentified developer, open Terminal and run:
   ```bash
   xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
   ```
3. Double-click `戰國BASARA 真田幸村傳.app` in **Applications** to open the launcher, click **Browse…**, and select your `CUSA04918` or `CUSA04243` directory.
   - The launcher automatically detects the Title ID and switches the game language (`繁體中文` / `日本語`).
4. Choose your graphics preset, display mode, or key bindings, then click **Launch Game**.

### Windows Setup
1. Extract `Basara-Yukimura-den-Win-v1.2.0.zip` to any writable folder (no Python or extra runtime required).
2. Double-click **`戰國BASARA 真田幸村傳.exe`** to open the native Win32 launcher.
3. Click **Browse…** to select your `CUSA04918` or `CUSA04243` directory (or place it inside `game\` next to the launcher for auto-detection).
4. Ensure your GPU driver supports Vulkan 1.3, adjust settings as desired, and click **Launch Game**.
   - On first launch (or when switching editions), the local image is prepared in ~1 second and cached automatically.

---

## In-Game Shortcuts

| Action | macOS | Windows |
| :--- | :--- | :--- |
| **Open In-Game Settings** | `⌘,` (or hold `Option` on launch) | `Insert` or Gamepad `R3 + L2` |
| **Open Key Bindings** | `⌘K` | Launcher **Key Bindings…** |
| **Take Lossless PNG Screenshot** | `F12` or `⌘⇧S` (or Menu Bar) | `F12` |
| **Render Frame Capture** | — | `F11` |
| **Quit Game** | `⌘Q` | Close Window / `Alt+F4` |

---

## Cheats

Click **Cheats…** in the launcher to configure per-Title-ID (`CUSA04918` / `CUSA04243`) cheats:

### Built-In Verified Cheats (macOS & Windows)
Verified directly against both `CUSA04918 (01.00)` and `CUSA04243 (01.00)` executables; all three can be enabled together:
1. **Bushin Gauge Won't Decrease**: Prevents Bushin drain and level drops (Lv.1–Lv.6) on damage or timer decay.
2. **Bushin Gauge ×10 Gain**: Multiplies Bushin gain by 10× for rapid Lv.6 charge.
3. **Sengoku Drive Stock Won't Decrease**: Activating Sengoku Drive does not consume drive stock.

> - **macOS**: Toggleable live in-game via `⌘,`.
> - **Windows**: Compiled automatically into `out\patches.bin` on launch.

### External GoldHEN `.json` Cheats (Windows Only)
The official `GoldHEN_Cheat_Repository` does not currently host public JSON cheats for `CUSA04918` or `CUSA04243`. If you have third-party GoldHEN `.json` cheat files for `CUSA04918 (01.00)` or `CUSA04243 (01.00)`:
1. Click **Cheats…** → **Import JSON…** (or copy them into `user\cheats\CUSA04918\` / `user\cheats\CUSA04243\`).
2. The launcher validates `TITLE_ID` and original bytes, relocates code caves automatically, and lets you toggle individual mods.

*(Note: macOS executes statically recompiled ARM64 code, so external x86-64 code-cave JSON patches are Windows-only.)*

---

## Patch / Update Management (`.pkg` Fan Translations & Mods)

Both **Windows** and **macOS** launchers include a built-in, zero-dependency **PS4 FPKG (`.pkg`) unpacker & non-destructive overlay manager**, designed for community update patches such as the fan-made **English Translation `.pkg` patch (`CUSA04243`)**:

1. Click **Patches…** in the launcher to open the Patch / Update Manager for your active game edition (`CUSA04243` / `CUSA04918`).
2. Click **Import .pkg…** and select the PS4 update `.pkg` file (or click **Import Folder…** to add an already-unpacked update or loose `nativePS4/` mod folder).
   - The launcher automatically verifies `sce_sys/param.sfo` (`TITLE_ID`, `APP_VER`, `CATEGORY`), decrypts standard PS4 FPKG / AES-XTS PFS / PFSC compressed blocks natively in C++, and extracts files into an isolated per-edition folder:
     - **macOS default**: `~/Library/Application Support/PS4Recomp/patches/<TITLE_ID>/`
     - **Windows default**: `Win Port\patches\<TITLE_ID>\`
3. Toggle individual patches on or off anytime. When launching, the launcher builds a **non-destructive overlay** (zero-copy symlinks on macOS; NTFS directory junctions & hardlinks on Windows) so your original base game dump is **never modified**.
   - **Windows**: Supports both asset overrides (`nativePS4/`) and modified `eboot.bin` / `sce_module/*.prx` inside update patches (automatically relinks `boot-linked.bin`).
   - **macOS**: Applies all asset overrides (`nativePS4/` — menus, UI text, textures, subtitles). Because macOS executes statically AOT-recompiled ARM64 binaries, modified x86-64 code inside a patch's `eboot.bin` is not executed.

---

## DLC Management

> **Note (Untested DLC)**: DLC management and mounting are implemented according to PS4 `libSceAppContent` and `param.sfo` specifications and have **not yet been tested with real DLC packages**. If you encounter any issues, please open an issue with your run log attached.

Click **Manage DLC…** in the launcher to manage extracted PS4 add-ons separately for `CUSA04918` and `CUSA04243`:
1. Place each unpacked DLC folder (containing `sce_sys/param.sfo` with `CATEGORY = ac` and matching `TITLE_ID`) into the edition's DLC directory (or pick a custom folder):
   - **macOS default**: `~/Library/Application Support/PS4Recomp/dlc/<TITLE_ID>/`
   - **Windows default**: `Win Port\dlc\<TITLE_ID>\`
2. View **Entitlement ID / DLC Name / Content ID / Status** and toggle individual DLCs on/off.

---

## Logs, Captures & Data Directories

Five one-click tool buttons at the bottom of the launcher open:

| Button | macOS Path | Windows Path |
| :--- | :--- | :--- |
| **Run Log** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_run.log` | `Win Port\user\run.log` |
| **Audio Log** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_audio.log` | `Win Port\user\audio_debug.log` |
| **Captures** | `~/Library/Application Support/PS4Recomp/screenshots/<TITLE_ID>/` | `Win Port\user\screenshots\` |
| **Saves** | `~/Library/Application Support/PS4Recomp/saves/<Title> [<TITLE_ID>]/` | `Win Port\user\savedata\<TITLE_ID>\` |
| **App Data** | `~/Library/Application Support/PS4Recomp/` | `Win Port\user\` |

---

## FAQ

### 1. Crashes or stuttering on 8 GB RAM machines?
- **macOS (M1 8 GB, etc.)**: Select the **Low / Smooth** preset (720p, PS4 Pro off, **Low-Memory Mode** on).
- **Windows (8 GB RAM)**: Ensure the Windows **paging file (virtual memory)** is enabled and select the **Low / Smooth** preset (720p + FSR 1 + Low-Memory Mode).

### 2. Windows reports Vulkan 1.3 unavailable or exits immediately?
- Update your NVIDIA / AMD / Intel GPU driver to the latest official release with **Vulkan 1.3** support.
- Click **Run Log** in the launcher to inspect `user\run.log` for exact diagnostics.

### 3. macOS says the app is "damaged" or cannot be opened?
- macOS Gatekeeper blocks unnotarized ad-hoc signed apps downloaded from the internet. Run the following in Terminal (adjust path if moved):
  ```bash
  xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
  ```

---

## License & Acknowledgements

Underlying runtimes, recompilers, and third-party components retain their respective open-source licenses (including **GPL-2.0-or-later** / **GPL-3.0**). See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for full details.

Built with gratitude upon:
- **[PS4Recomp](https://github.com/PS4Recomp)** — PS4 ARM64 static recompiler & macOS Metal runtime foundation
- **[razzconnect/basara4-native-pc](https://github.com/razzconnect/basara4-native-pc)** — Windows native runtime, MT Framework patching & Vulkan integration
- **[shadPS4](https://github.com/shadps4-emu/shadPS4)** / **SpartanPort** — Vulkan 1.3 video core & shader recompiler
- **LibAtrac9** / **FFmpeg** / **SDL3** / **FSR-Vulkan** / **Dear ImGui** / **FreeType**
