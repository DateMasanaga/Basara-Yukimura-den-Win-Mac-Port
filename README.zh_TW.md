<p align="right">
  <a href="README.md">English</a> | <a href="README.zh_CN.md">简体中文</a> | <b>繁體中文</b>
</p>

# 《戰國BASARA 真田幸村傳》原生移植版 (macOS & Windows)

**`Basara-Yukimura-den-Win&Mac-Port` · v1.2.0**

> 本專案為 PS4 版《戰國BASARA 真田幸村傳》（繁中版 `CUSA04918` / 日版 `CUSA04243`）的原生桌面端移植啟動器與執行環境整合發行版，同時提供 **macOS Apple Silicon 原生 Metal 版** 與 **Windows x86-64 原生 Vulkan 版**。
>
> **免責聲明**：本專案**不包含任何受版權保護的遊戲檔案、韌體、金鑰或 DLC 資料**。執行遊戲需要您自行準備合法提取並解密的 PS4 正版遊戲資料目錄。

---

## 目錄

- [支援的遊戲版本](#支援的遊戲版本)
- [主要特色](#主要特色)
- [系統與硬體配置需求](#系統與硬體配置需求)
- [快速開始](#快速開始)
- [遊戲內快捷鍵](#遊戲內快捷鍵)
- [作弊功能說明](#作弊功能說明)
- [補丁 / 更新管理（支援 `.pkg`）](#補丁--更新管理支援-pkg-英文化補丁與-mod)
- [DLC 管理說明](#dlc-管理說明)
- [日誌、截圖與資料目錄](#日誌截圖與資料目錄)
- [常見問題 (FAQ)](#常見問題-faq)
- [開源協議與致謝](#開源協議與致謝)

---

## 支援的遊戲版本

macOS 版與 Windows 版均在**同一個啟動器內原生支援雙版本**，透過讀取所選目錄中的 `sce_sys/param.sfo` 自動偵測版本，存檔、設定、作弊與 DLC 均依版本嚴格隔離，互不干擾：

| 版本代號 (Title ID) | 區域與遊戲內語言 | 版本號 | macOS 支援 | Windows 支援 |
| :--- | :--- | :--- | :---: | :---: |
| **`CUSA04918`** | 港台亞版（繁體中文） | `01.00` | ✅ 內建獨立重編譯核心 | ✅ 自動建置本地映像 |
| **`CUSA04243`** | 日本版（日語） | `01.00` | ✅ 內建獨立重編譯核心 | ✅ 自動建置本地映像 |

> 提示：本作繁中版（`CUSA04918`）與日版（`CUSA04243`）在 PS4 上各自僅內建單一遊戲語言，切換目錄時啟動器會自動對應所屬遊戲語言與核心。

---

## 主要特色

- **100% 原生介面（零 Python / Electron 相依性）**
  - macOS 版採用純原生 **Cocoa / AppKit** 介面（`Sengoku Basara Sanada Yukimura-den Mac`）；Windows 版採用純原生 **Win32 C++** 介面（`Sengoku Basara Sanada Yukimura-den Win`），免安裝解壓即用。
  - 啟動器介面完整支援 **繁體中文 / 简体中文 / English** 三語切換，雙擊始終先開啟啟動器設定頁。
- **雙平台原生圖形與音訊引擎**
  - **macOS**：Apple Silicon ARM64 靜態重編譯（AOT）+ 原生 **Metal** 渲染 + **MetalFX** 超解析度 + 原生 CoreAudio / NGS2 音訊引擎。
  - **Windows**：x86-64 原生執行 + **Vulkan 1.3** 渲染核心 + **FSR 1 / RCAS** 銳化 + SDL3 / LibAtrac9 音訊引擎。
- **豐富的畫質與效能預設**
  - 內建三檔硬體預設：**低配流暢（8GB 記憶體 / 內顯）**、**均衡推薦（1080p 原生）**、**高配極致（2K / 高畫質）** 及 **自訂**。
  - 支援視窗化 / 無邊框視窗化 / 全螢幕、多種內部解析度（最高 4K 2160p）、非等向過濾（2× ~ 16×）、垂直同步、低記憶體最佳化模式、左上角效能監控面板（Metal HUD / FPS 面板）。
  - Windows 版支援解鎖幀率上限（60 / 90 / 120 / 144 / 165 / 240 FPS / 無限制）。
- **完整的輸入與手把支援**
  - 支援鍵盤/滑鼠視覺化自訂按鍵對應（支援左/右 Shift、Ctrl、Alt、滑鼠按鍵），即改即生效。
  - 原生支援主流手把（DualSense / DualShock 4 / Xbox / Switch Pro），Windows 版隨附通用手把映射工具。
- **內建作弊、DLC 管理與遊戲內截圖**
  - 依 `CUSA04918` / `CUSA04243` 獨立管理內建作弊（Windows 版額外支援匯入第三方 GoldHEN `.json` 金手指）與解包 DLC。
  - 支援遊戲內快捷鍵無損 PNG 截圖，並在啟動器內提供「執行日誌」「音訊日誌」「截圖與擷取」「存檔目錄」「應用資料目錄」五大一鍵直達按鈕。

---

## 系統與硬體配置需求

### macOS 版（Apple Silicon）

| 項目 | 最低配置 | 推薦配置 |
| :--- | :--- | :--- |
| **系統版本** | macOS 13.0 Ventura 及以上 | macOS 14.0 Sonoma / 15.0 Sequoia 及以上 |
| **晶片** | Apple M1（全系列 Apple Silicon） | Apple M1 Pro / M2 / M3 / M4 及以上 |
| **記憶體** | 8 GB 統一記憶體（建議選「低配流暢」+ 勾選「低記憶體最佳化」） | 16 GB 及以上統一記憶體 |
| **圖形介面** | Apple Metal（原生支援） | Apple Metal + MetalFX |
| **儲存空間** | 約 12 GB 可用空間（單版本遊戲本體約 11 GB + 啟動器約 250 MB；同時存放雙版本需約 24 GB） | 15 GB 以上 SSD 固態硬碟 |

> 註：macOS 版僅支援 Apple Silicon（ARM64）晶片，不支援 Intel Mac。

### Windows 版（x86-64）

| 項目 | 最低配置 | 推薦配置 |
| :--- | :--- | :--- |
| **作業系統** | Windows 10 (1903+) 64 位元 | Windows 10 (22H2) / Windows 11 64 位元 |
| **處理器 (CPU)** | 64 位元處理器，須支援 **AVX / BMI1 / MOVBE / LZCNT / F16C**<br>（Intel 第 4 代 Haswell 2013+ / AMD Ryzen 全系列及以上） | Intel 第 8 代 Core i5 / AMD Ryzen 5 3600 及以上 |
| **顯示卡 (GPU)** | 支援 **Vulkan 1.3** 的獨顯或內顯（須更新至最新官方驅動）<br>如 GTX 1050 / RX 560 / Intel Xe / Radeon 680M | GTX 1660 / RTX 2060 / RX 5600 XT 及以上（4 GB+ 顯存） |
| **記憶體 (RAM)** | **8 GB**（請確保開啟 Windows 虛擬記憶體，並選用「低配流暢」預設） | **16 GB** 及以上（2K / 4K 建議 16 GB+） |
| **儲存空間** | 約 12 GB 可用空間（單版本遊戲本體約 11 GB + 啟動器與本地快取約 300 MB；同時存放雙版本需約 24 GB） | 15 GB 以上 SSD 固態硬碟 |

---

## 快速開始

### 準備工作
請先前往本儲存庫 [Releases](../../releases) 下載對應平台的 `v1.2.0` 安裝檔，並準備好合法提取的 PS4 解包遊戲目錄（繁中版 `CUSA04918` 或日版 `CUSA04243`），目錄內應包含：
- `eboot.bin`
- `sce_sys/param.sfo`
- `sce_module/libc.prx`（及其他 `.prx`）
- `nativePS4/`（遊戲資源檔）

### macOS 版使用步驟
1. 雙擊開啟 `Basara-Yukimura-den-Mac-v1.2.0.dmg`，將 **`戰國BASARA 真田幸村傳.app` 拖入「應用程式」(Applications) 資料夾**。
2. 若首次雙擊時系統提示「無法驗證開發者」或「已損毀」，請開啟終端機執行以下指令解除隔離屬性：
   ```bash
   xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
   ```
3. 在「應用程式」中雙擊開啟 `.app` 啟動器介面，點擊遊戲目錄右側的 **「選擇目錄…」**，指向您的 `CUSA04918` 或 `CUSA04243` 目錄。
   - 選定目錄後，啟動器會自動識別版本並切換對應的遊戲語言（`繁體中文` / `日本語`）。
4. 依您的裝置選擇畫質預設、視窗模式、解析度或自訂按鍵對應，點擊 **「啟動遊戲」** 即可。

### Windows 版使用步驟
1. 將 `Basara-Yukimura-den-Win-v1.2.0.zip` 解壓縮至任意無特殊權限限制的目錄（無須安裝 Python 或額外執行階段套件）。
2. 雙擊 **`戰國BASARA 真田幸村傳.exe`** 開啟原生 Windows 啟動器設定介面。
3. 點擊 **「選擇目錄…」** 指向您的 `CUSA04918` 或 `CUSA04243` 目錄（亦可直接將遊戲資料夾放入程式旁的 `game\` 目錄中自動偵測）。
4. 確認顯示卡驅動支援 Vulkan 1.3，依需求調整預設、解析度、幀率與按鍵對應後，點擊 **「啟動遊戲」**。
   - 首次啟動（或切換 `CUSA04918` / `CUSA04243` 時）會在 1 秒內自動建置本地連結映像，後續即可秒開。

---

## 遊戲內快捷鍵

| 功能 | macOS 版快捷鍵 | Windows 版快捷鍵 |
| :--- | :--- | :--- |
| **開啟遊戲內設定選單** | `⌘,` 或按住 `Option` 鍵（啟動時） | `Insert` 鍵 或 手把 `R3 + L2` |
| **開啟按鍵對應編輯器** | `⌘K` | 啟動器「按鍵映射…」 |
| **遊戲內無損 PNG 截圖** | `F12` 或 `⌘⇧S`（或選單列「擷取遊戲畫面」） | `F12` |
| **渲染幀診斷擷取** | — | `F11` |
| **結束遊戲** | `⌘Q` | 視窗關閉按鈕 / `Alt+F4` |

---

## 作弊功能說明

點擊啟動器中的 **「作弊選項…」** 即可依目前所選遊戲版本（`CUSA04918` / `CUSA04243`）獨立開關作弊：

### 內建原生作弊（macOS & Windows 雙平台支援）
經由兩版執行檔實測定位驗證，不修改無關記憶體，支援同時啟用：
1. **武心不減**：受擊與倒數計時均不會扣除武心槽或降低武心等級（壹 ~ 陸）。
2. **武心 10 倍快速蓄力**：攻擊獲取武心速度提升至 10 倍，迅速升滿至 陸 級。
3. **戰極驅動不消耗次數**：發動戰極驅動時不消耗驅動次數（Sengoku Drive Stock）。

> - **macOS 版**：支援在啟動器或**遊戲內按 `⌘,` 即時開關**，立即生效。
> - **Windows 版**：在啟動器勾選後會自動編譯寫入 `out\patches.bin` 並於下次啟動生效。

### 外部 GoldHEN `.json` 金手指（僅 Windows 版）
官方 `GoldHEN_Cheat_Repository` 目前尚未收錄 `CUSA04918` / `CUSA04243` 的公開 JSON 檔案。若您持有第三方社群製作、適用於 `CUSA04918 (01.00)` 或 `CUSA04243 (01.00)` 的標準 GoldHEN `.json` 金手指檔案：
1. 在 Windows 啟動器點擊 **「作弊選項…」** → **「匯入 GoldHEN JSON…」**（或手動放入 `user\cheats\CUSA04918\` / `user\cheats\CUSA04243\`）。
2. 啟動器會自動校驗 `TITLE_ID` 與原始位元組，並支援程式碼洞（Code Cave）自動重定位，勾選對應項目後啟動遊戲即可生效。

*(註：macOS 版執行靜態重編譯的 ARM64 程式碼，因此無法直接載入針對 PS4 x86-64 的外部程式碼洞 JSON。)*

---

## 補丁 / 更新管理（支援 `.pkg` 英文化補丁與 Mod）

**Windows 版**與 **macOS 版**啟動器均內建零相依性的 **PS4 FPKG (`.pkg`) 解包器與非破壞性覆蓋掛載引擎**，可直接相容社群製作的 **PS4 `.pkg` 更新補丁（例如 `CUSA04243` 英文化補丁）**：

1. 在啟動器點擊 **「補丁/更新…」**，自動進入目前遊戲版本（`CUSA04243` / `CUSA04918`）的獨立補丁管理視窗。
2. 點擊 **「匯入 .pkg 補丁…」** 選擇 `.pkg` 更新包（或點擊 **「匯入資料夾…」** 加入已解包的更新目錄 / 散裝 `nativePS4/` 資源補丁）：
   - 啟動器會自動校驗 `sce_sys/param.sfo`（`TITLE_ID`、`APP_VER`、`CATEGORY`），原生解密並解壓標準 PS4 FPKG / AES-XTS PFS / PFSC 壓縮區塊，提取到依版本隔離的補丁目錄：
     - **macOS 預設目錄**：`~/Library/Application Support/PS4Recomp/patches/<TITLE_ID>/`
     - **Windows 預設目錄**：`Win Port\patches\<TITLE_ID>\`
3. 在清單中可隨時勾選啟用或停用任意補丁。啟動遊戲時採用**非破壞性覆蓋層**（macOS 使用零拷貝軟連結；Windows 使用 NTFS 目錄聯接與硬連結），**絕不修改原始遊戲本體目錄**。
   - **Windows 版**：同時相容資源替換（`nativePS4/`）與補丁內更新的 `eboot.bin` / `sce_module/*.prx`（自動重新連結產生 `boot-linked.bin`）。
   - **macOS 版**：完整覆蓋生效所有遊戲資源檔（`nativePS4/` 中的選單、文字、貼圖、字幕等）；因 macOS 執行靜態重編譯的 ARM64 核心，若補丁更動了 `eboot.bin` 機器碼則僅資源部分生效。

---

## DLC 管理說明

> **注意（未測試 DLC）**：DLC 管理與掛載功能依據 PS4 `libSceAppContent` 與 `param.sfo` 規範實作，目前**尚未經過真實 DLC 資料實測**。如在使用過程中遇到載入問題，歡迎在 Issues 中附上執行日誌回饋。

點擊啟動器中的 **「DLC 管理…」**，自動依目前版本（`CUSA04918` / `CUSA04243`）獨立管理解包後的 PS4 DLC：

1. 每個 DLC 應為獨立的解包資料夾，內部包含 `sce_sys/param.sfo`（且 `CATEGORY = ac`、`TITLE_ID` 與目前遊戲一致）。
2. 將 DLC 資料夾放入對應版本的預設 DLC 目錄（或在「DLC 管理…」中點擊「選擇目錄…」指定自訂目錄）：
   - **macOS 預設目錄**：`~/Library/Application Support/PS4Recomp/dlc/<TITLE_ID>/`
   - **Windows 預設目錄**：`Win Port\dlc\<TITLE_ID>\`
3. 在管理員清單中可檢視 **Entitlement ID / DLC 名稱 / Content ID / 狀態**，並可對每一項 DLC 單獨勾選啟用或停用，下次啟動遊戲生效。

---

## 日誌、截圖與資料目錄

啟動器底部提供 5 個一鍵快捷入口，對應路徑如下：

| 啟動器按鈕 | macOS 版路徑 | Windows 版路徑 |
| :--- | :--- | :--- |
| **執行日誌** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_run.log` | `Win Port\user\run.log` |
| **音訊日誌** | `~/Library/Application Support/PS4Recomp/logs/<TITLE_ID>_audio.log` | `Win Port\user\audio_debug.log` |
| **截圖與擷取** | `~/Library/Application Support/PS4Recomp/screenshots/<TITLE_ID>/` | `Win Port\user\screenshots\` |
| **存檔目錄** | `~/Library/Application Support/PS4Recomp/saves/<遊戲名> [<TITLE_ID>]/` | `Win Port\user\savedata\<TITLE_ID>\` |
| **應用資料目錄** | `~/Library/Application Support/PS4Recomp/` | `Win Port\user\` |

---

## 常見問題 (FAQ)

### 1. 8 GB 記憶體電腦閃退或卡頓怎麼辦？
- **macOS (M1 8GB 等)**：在啟動器選擇 **「低配流暢」** 預設（720p、關閉 PS4 Pro 模式、開啟 **「低記憶體最佳化」**）。
- **Windows (8GB RAM)**：請確保 Windows 系統已開啟**虛擬記憶體（分頁檔）**，並在啟動器選擇 **「低配流暢」** 預設（720p + FSR 1 + 低記憶體最佳化）。

### 2. Windows 版提示 Vulkan 1.3 無法使用或啟動閃退？
- 請前往 NVIDIA / AMD / Intel 官網下載並安裝最新顯示卡驅動程式，確保系統支援 **Vulkan 1.3**。
- 若仍閃退，請點擊啟動器底部的 **「執行日誌」** 檢視 `user\run.log` 中的錯誤資訊。

### 3. macOS 版雙擊提示「已損毀」或無法開啟？
- 這是 macOS Gatekeeper 對未公證本地簽章應用程式的預設攔截。請開啟終端機執行（以放入「應用程式」資料夾為例）：
  ```bash
  xattr -cr "/Applications/戰國BASARA 真田幸村傳.app"
  ```
  執行後重新雙擊即可正常開啟。

---

## 開源協議與致謝

本專案底層執行環境、重編譯器與第三方元件遵循各自開源協議（包含 **GPL-2.0-or-later** / **GPL-3.0** 等），完整協議與元件聲明請參閱 [LICENSE](LICENSE) 與 [NOTICE.md](NOTICE.md)。

特別鳴謝以下開源專案與社群貢獻者：
- **[PS4Recomp](https://github.com/PS4Recomp)** — PS4 ARM64 靜態重編譯框架與 macOS Metal 執行環境基礎
- **[razzconnect/basara4-native-pc](https://github.com/razzconnect/basara4-native-pc)** — Windows 原生執行環境架構、MT Framework 補丁與 Vulkan 整合參考
- **[shadPS4](https://github.com/shadps4-emu/shadPS4)** / **SpartanPort** — Vulkan 1.3 GPU 渲染核心與著色器重編譯器
- **LibAtrac9** / **FFmpeg** / **SDL3** / **FSR-Vulkan** / **Dear ImGui** / **FreeType**
