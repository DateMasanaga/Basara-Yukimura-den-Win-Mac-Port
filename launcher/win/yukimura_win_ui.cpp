#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shellapi.h>

#include "yukimura_preparer.hpp"
#include "../common/ps4_pkg_patch.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

// ---- UTF-8 / UTF-16 helpers ----
std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// ---- Dynamic Vulkan GPU Probe (no hard DLL import) ----
struct VkGpuInfo {
    int index = 0;
    std::string name;
    uint32_t type = 0; // 1 = iGPU, 2 = dGPU
    uint32_t major = 0, minor = 0;
};

struct VkProbeResult {
    bool loaded = false;
    uint32_t loader_major = 0, loader_minor = 0;
    std::vector<VkGpuInfo> gpus;
};

VkProbeResult probe_vulkan() {
    VkProbeResult res;
    HMODULE vk = LoadLibraryW(L"vulkan-1.dll");
    if (!vk) return res;
    res.loaded = true;

    using PFN_EnumVer = int32_t (WINAPI *)(uint32_t*);
    auto enum_ver = reinterpret_cast<PFN_EnumVer>(GetProcAddress(vk, "vkEnumerateInstanceVersion"));
    if (enum_ver) {
        uint32_t v = 0;
        if (enum_ver(&v) == 0) {
            res.loader_major = (v >> 22) & 0x7fu;
            res.loader_minor = (v >> 12) & 0x3ffu;
        }
    } else {
        res.loader_major = 1; res.loader_minor = 0;
    }

    struct VkAppInfo {
        uint32_t sType; const void* pNext; const char* appName; uint32_t appVer;
        const char* engName; uint32_t engVer; uint32_t apiVer;
    };
    struct VkInstCreate {
        uint32_t sType; const void* pNext; uint32_t flags; const VkAppInfo* appInfo;
        uint32_t layerCount; const char* const* layers; uint32_t extCount; const char* const* exts;
    };
    struct VkPhysProps {
        uint32_t apiVersion, driverVersion, vendorID, deviceID, deviceType;
        char deviceName[256];
        uint8_t uuid[16], limits[504], sparse[20];
    };

    using PFN_CreateInst = int32_t (WINAPI *)(const VkInstCreate*, const void*, void**);
    using PFN_DestroyInst = void (WINAPI *)(void*, const void*);
    using PFN_EnumDevs = int32_t (WINAPI *)(void*, uint32_t*, void**);
    using PFN_GetProps = void (WINAPI *)(void*, VkPhysProps*);

    auto create_inst = reinterpret_cast<PFN_CreateInst>(GetProcAddress(vk, "vkCreateInstance"));
    auto destroy_inst = reinterpret_cast<PFN_DestroyInst>(GetProcAddress(vk, "vkDestroyInstance"));
    auto enum_devs = reinterpret_cast<PFN_EnumDevs>(GetProcAddress(vk, "vkEnumeratePhysicalDevices"));
    auto get_props = reinterpret_cast<PFN_GetProps>(GetProcAddress(vk, "vkGetPhysicalDeviceProperties"));

    if (create_inst && destroy_inst && enum_devs && get_props) {
        VkAppInfo ai{1, nullptr, "YukimuraLauncher", 1, "Yukimura", 1, (1u << 22) | (2u << 12)};
        VkInstCreate ci{2, nullptr, 0, &ai, 0, nullptr, 0, nullptr};
        void* inst = nullptr;
        if (create_inst(&ci, nullptr, &inst) == 0 && inst) {
            uint32_t count = 0;
            if (enum_devs(inst, &count, nullptr) == 0 && count > 0) {
                std::vector<void*> devs(count);
                if (enum_devs(inst, &count, devs.data()) == 0) {
                    for (uint32_t i = 0; i < count; ++i) {
                        VkPhysProps p{};
                        get_props(devs[i], &p);
                        p.deviceName[255] = '\0';
                        res.gpus.push_back({
                            int(i), std::string(p.deviceName), p.deviceType,
                            (p.apiVersion >> 22) & 0x7fu, (p.apiVersion >> 12) & 0x3ffu
                        });
                    }
                }
            }
            destroy_inst(inst, nullptr);
        }
    }
    FreeLibrary(vk);
    return res;
}

// ---- Keybind definitions (matches Mac Port PS4KeybindEditor + runtime_pad.c) ----
struct KeybindDef {
    const char* id;
    const wchar_t* label_zhs;
    const wchar_t* label_zht;
    const wchar_t* label_en;
    const char* default_key;
};

static const KeybindDef kKeybinds[] = {
    {"square",   L"□ 方块（普通攻击）",     L"□ 方塊（普通攻擊）",     L"Square (Normal Attack)",     "E"},
    {"triangle", L"△ 三角（固有技 1）",      L"△ 三角（固有技 1）",      L"Triangle (Skill 1)",         "Q"},
    {"cross",    L"× 叉号（跳跃 / 确认）",   L"× 叉號（跳躍 / 確認）",   L"Cross (Jump / Confirm)",     "Space"},
    {"circle",   L"○ 圆圈（BASARA / 取消）", L"○ 圓圈（BASARA / 取消）", L"Circle (BASARA / Cancel)",   "Left Shift"},
    {"l1",       L"L1（防御 / 回避）",       L"L1（防禦 / 迴避）",       L"L1 (Guard / Dash)",          "1"},
    {"r1",       L"R1（固有奥义 / 技 2）",   L"R1（固有奧義 / 技 2）",   L"R1 (Special Skill 2)",       "3"},
    {"l2",       L"L2（战国驱动）",          L"L2（戰國驅動）",          L"L2 (Sengoku Drive)",         "R"},
    {"r2",       L"R2（固有技 3）",          L"R2（固有技 3）",          L"R2 (Special Skill 3)",       "F"},
    {"l3",       L"L3（左摇杆按压）",        L"L3（左類比按壓）",        L"L3 (Left Stick Click)",      "Z"},
    {"r3",       L"R3（锁定 / 镜头回正）",   L"R3（鎖定 / 視角回正）",   L"R3 (Lock-On / Camera)",      "C"},
    {"options",  L"Options（暂停菜单）",     L"Options（暫停選單）",     L"Options (Pause Menu)",       "Return"},
    {"touchpad", L"Touchpad（挑衅）",        L"Touchpad（挑釁）",        L"Touchpad (Taunt)",           "Tab"},
    {"up",       L"方向键 上（D-Pad Up）",   L"方向鍵 上（D-Pad Up）",   L"D-Pad Up",                   "I"},
    {"down",     L"方向键 下（D-Pad Down）", L"方向鍵 下（D-Pad Down）", L"D-Pad Down",                 "K"},
    {"left",     L"方向键 左（D-Pad Left）", L"方向鍵 左（D-Pad Left）", L"D-Pad Left",                 "J"},
    {"right",    L"方向键 右（D-Pad Right）",L"方向鍵 右（D-Pad Right）",L"D-Pad Right",                "L"},
};
constexpr int kKeybindCount = int(sizeof(kKeybinds) / sizeof(kKeybinds[0]));

// ---- Launcher Settings ----
struct Settings {
    std::string game_dir;
    int preset = 1;       // 0=Low, 1=Balanced, 2=High, 3=Custom
    int window_mode = 0;  // 0=Windowed, 1=Borderless, 2=Fullscreen
    int resolution = 3;   // 0=540p, 1=720p, 2=900p, 3=1080p(native), 4=1440p, 5=4K
    int fps_limit = 60;   // 60,90,120,144,165,240,0(Unlimited)
    int aniso = 8;        // 0,2,4,8,16
    int gpu_index = -1;   // -1=Auto (prefer dGPU)
    int lang = 0;         // 0=Simplified Chinese, 1=Traditional Chinese, 2=English
    bool fsr1 = false;
    bool rcas = true;
    bool vsync = true;
    bool low_mem = false;
    bool hud = false;     // Top-left FPS HUD
    bool vibration = true;
    bool remember = true;
    std::array<std::string, kKeybindCount> keys;
    std::map<std::string, uint32_t> cheat_flags_by_tid;
    std::map<std::string, std::string> dlc_dir_by_tid;
    std::map<std::string, std::set<std::string>> dlc_disabled_by_tid;
    std::map<std::string, std::string> patch_dir_by_tid;
    std::map<std::string, std::set<std::string>> patch_disabled_by_tid;
    std::map<std::string, std::set<std::string>> goldhen_enabled_by_tid;

    Settings() { reset_keys(); }
    void reset_keys() {
        for (int i = 0; i < kKeybindCount; ++i) keys[i] = kKeybinds[i].default_key;
    }
};

static const char* kWindowModeKeys[] = {"windowed", "borderless", "fullscreen"};
static const char* kResKeys[] = {"540p", "720p", "900p", "native", "1440p", "4K"};
static const int kFpsValues[] = {60, 90, 120, 144, 165, 240, 0};
static const int kAnisoValues[] = {0, 2, 4, 8, 16};

int detect_default_preset() {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        uint64_t gib = ms.ullTotalPhys / (1024ULL * 1024ULL * 1024ULL);
        if (gib <= 9) return 0;  // 8GB RAM -> Low-Memory Smooth preset
        if (gib >= 24) return 2; // 24GB+ -> High Quality preset
    }
    return 1; // Balanced
}

void apply_preset(Settings& s, int p) {
    s.preset = p;
    if (p == 0) {
        s.resolution = 1; // 720p
        s.fps_limit = 60;
        s.aniso = 2;
        s.fsr1 = true;
        s.rcas = false;
        s.vsync = true;
        s.low_mem = true;
    } else if (p == 1) {
        s.resolution = 3; // 1080p native
        s.fps_limit = 60;
        s.aniso = 8;
        s.fsr1 = false;
        s.rcas = true;
        s.vsync = true;
        s.low_mem = false;
    } else if (p == 2) {
        s.resolution = 4; // 1440p
        s.fps_limit = 120;
        s.aniso = 16;
        s.fsr1 = false;
        s.rcas = true;
        s.vsync = true;
        s.low_mem = false;
    }
}

// ---- Paths & Persistence ----
fs::path g_root_dir;
fs::path g_bin_dir;
fs::path g_user_dir;
fs::path g_out_dir;
VkProbeResult g_vk;
Settings g_cfg;
std::string g_detected_title_id;

void refresh_detected_title_id() {
    g_detected_title_id.clear();
    if (g_cfg.game_dir.empty()) return;
    yukimura::SfoInfo sfo;
    std::string err;
    if (yukimura::read_sfo(fs::path(to_wide(g_cfg.game_dir)) / "sce_sys" / "param.sfo", sfo, err) && !sfo.title_id.empty()) {
        g_detected_title_id = sfo.title_id;
    }
}

std::string active_title_id() {
    return g_detected_title_id.empty() ? std::string("CUSA04918") : g_detected_title_id;
}

fs::path get_dlc_dir_for_tid(const std::string& tid) {
    auto it = g_cfg.dlc_dir_by_tid.find(tid);
    if (it != g_cfg.dlc_dir_by_tid.end() && !it->second.empty()) {
        return fs::path(to_wide(it->second));
    }
    return g_root_dir / "dlc" / tid;
}

fs::path get_patches_dir_for_tid(const std::string& tid) {
    auto it = g_cfg.patch_dir_by_tid.find(tid);
    if (it != g_cfg.patch_dir_by_tid.end() && !it->second.empty()) {
        return fs::path(to_wide(it->second));
    }
    return g_root_dir / "patches" / tid;
}

std::vector<fs::path> collect_enabled_patch_dirs(const std::string& tid) {
    std::vector<fs::path> enabled;
    auto it_dis = g_cfg.patch_disabled_by_tid.find(tid);
    for (const auto& pe : ps4patch::scan_patches_dir(get_patches_dir_for_tid(tid), tid)) {
        bool disabled = (it_dis != g_cfg.patch_disabled_by_tid.end() && it_dis->second.count(pe.folder_name) > 0);
        if (pe.valid && !disabled) {
            enabled.push_back(pe.folder_path);
        }
    }
    return enabled;
}

fs::path get_cheats_dir_for_tid(const std::string& tid) {
    return g_user_dir / "cheats" / tid;
}

std::set<std::string> split_csv_set(const std::string& s) {
    std::set<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) item.erase(item.begin());
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t' || item.back() == '\r')) item.pop_back();
        if (!item.empty()) out.insert(item);
    }
    return out;
}

std::string join_csv_set(const std::set<std::string>& s) {
    std::string out;
    for (const auto& v : s) {
        if (!out.empty()) out += ",";
        out += v;
    }
    return out;
}

int detect_system_lang() {
    LANGID lid = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(lid) == LANG_CHINESE) {
        WORD sub = SUBLANGID(lid);
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) {
            return 1; // 繁體中文
        }
        return 0; // 简体中文
    }
    return 2; // English
}

const wchar_t* Lstr(const wchar_t* zhs, const wchar_t* zht, const wchar_t* en) {
    if (g_cfg.lang == 0) return zhs;
    if (g_cfg.lang == 1) return zht;
    return en;
}

std::wstring ready_status_text() {
    if (g_cfg.game_dir.empty()) {
        return Lstr(L"请选择游戏目录 (CUSA04918 / CUSA04243)",
                    L"請選擇遊戲目錄 (CUSA04918 / CUSA04243)",
                    L"Select game folder (CUSA04918 / CUSA04243)");
    }
    std::wstring tid = g_detected_title_id.empty() ? L"PS4" : to_wide(g_detected_title_id);
    size_t active_patches = collect_enabled_patch_dirs(active_title_id()).size();
    std::wstring base = std::wstring(Lstr(L"就绪 · ", L"就緒 · ", L"Ready · ")) + tid;
    if (active_patches > 0) {
        base += Lstr(L" · 补丁 ", L" · 補丁 ", L" · Patches: ") + std::to_wstring(active_patches);
    }
    return base;
}

std::string autodetect_game_dir() {
    std::error_code ec;
    fs::path game_sub = g_root_dir / "game";
    if (yukimura::is_valid_game_dir(game_sub)) return game_sub.u8string().empty() ? game_sub.string() : to_utf8(game_sub.wstring());
    if (fs::is_directory(game_sub, ec)) {
        for (const auto& entry : fs::directory_iterator(game_sub, ec)) {
            if (entry.is_directory(ec) && yukimura::is_valid_game_dir(entry.path())) {
                return to_utf8(entry.path().wstring());
            }
        }
    }
    if (yukimura::is_valid_game_dir(g_root_dir.parent_path())) {
        return to_utf8(g_root_dir.parent_path().wstring());
    }
    for (const char* cand : {"CUSA04918", "CUSA04243"}) {
        fs::path p1 = g_root_dir / cand;
        if (yukimura::is_valid_game_dir(p1)) return to_utf8(p1.wstring());
        fs::path p2 = g_root_dir.parent_path() / cand;
        if (yukimura::is_valid_game_dir(p2)) return to_utf8(p2.wstring());
    }
    return {};
}

void load_all_settings() {
    g_cfg = Settings{};
    g_cfg.lang = detect_system_lang();
    apply_preset(g_cfg, detect_default_preset());

    std::ifstream sf(g_user_dir / "settings.cfg");
    if (sf) {
        std::string line;
        while (std::getline(sf, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
            if (k == "game_dir") g_cfg.game_dir = v;
            else if (k == "preset") g_cfg.preset = std::clamp(std::atoi(v.c_str()), 0, 3);
            else if (k == "window_mode") g_cfg.window_mode = std::clamp(std::atoi(v.c_str()), 0, 2);
            else if (k == "resolution") g_cfg.resolution = std::clamp(std::atoi(v.c_str()), 0, 5);
            else if (k == "fps_limit") g_cfg.fps_limit = std::atoi(v.c_str());
            else if (k == "aniso") g_cfg.aniso = std::atoi(v.c_str());
            else if (k == "gpu_index") g_cfg.gpu_index = std::atoi(v.c_str());
            else if (k == "lang") g_cfg.lang = std::clamp(std::atoi(v.c_str()), 0, 2);
            else if (k == "fsr1") g_cfg.fsr1 = (v == "1");
            else if (k == "rcas") g_cfg.rcas = (v == "1");
            else if (k == "vsync") g_cfg.vsync = (v == "1");
            else if (k == "low_mem") g_cfg.low_mem = (v == "1");
            else if (k == "hud") g_cfg.hud = (v == "1");
            else if (k == "vibration") g_cfg.vibration = (v == "1");
            else if (k.rfind("cheats_", 0) == 0 && k.size() > 7) {
                g_cfg.cheat_flags_by_tid[k.substr(7)] = uint32_t(std::atoi(v.c_str()) & 0x7);
            } else if (k.rfind("dlc_dir_", 0) == 0 && k.size() > 8) {
                g_cfg.dlc_dir_by_tid[k.substr(8)] = v;
            } else if (k.rfind("dlc_disabled_", 0) == 0 && k.size() > 13) {
                g_cfg.dlc_disabled_by_tid[k.substr(13)] = split_csv_set(v);
            } else if (k.rfind("patch_dir_", 0) == 0 && k.size() > 10) {
                g_cfg.patch_dir_by_tid[k.substr(10)] = v;
            } else if (k.rfind("patch_disabled_", 0) == 0 && k.size() > 15) {
                g_cfg.patch_disabled_by_tid[k.substr(15)] = split_csv_set(v);
            } else if (k.rfind("goldhen_on_", 0) == 0 && k.size() > 11) {
                g_cfg.goldhen_enabled_by_tid[k.substr(11)] = split_csv_set(v);
            }
        }
    }

    // Sync any live changes made inside the in-game overlay (user/yukimura.ini)
    std::ifstream ini(g_user_dir / "yukimura.ini");
    if (ini) {
        std::string line;
        while (std::getline(ini, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
            if (k == "display_mode") {
                for (int i = 0; i < 3; ++i) if (v == kWindowModeKeys[i]) g_cfg.window_mode = i;
            } else if (k == "vsync") g_cfg.vsync = (v == "1");
            else if (k == "rcas") g_cfg.rcas = (v == "1");
            else if (k == "fsr1") g_cfg.fsr1 = (v == "1");
            else if (k == "show_fps") g_cfg.hud = (v == "1");
            else if (k == "vibration") g_cfg.vibration = (std::atoi(v.c_str()) > 0);
        }
    }

    if (g_cfg.game_dir.empty() || !yukimura::is_valid_game_dir(fs::path(to_wide(g_cfg.game_dir)))) {
        std::string auto_dir = autodetect_game_dir();
        if (!auto_dir.empty()) g_cfg.game_dir = auto_dir;
    }
    refresh_detected_title_id();

    std::ifstream kf(g_user_dir / "keybinds.cfg");
    if (kf) {
        std::string line;
        while (std::getline(kf, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
            for (int i = 0; i < kKeybindCount; ++i) {
                if (k == kKeybinds[i].id && !v.empty()) g_cfg.keys[i] = v;
            }
        }
    }
}

void save_keybinds() {
    std::error_code ec;
    fs::create_directories(g_user_dir, ec);
    std::ofstream kf(g_user_dir / "keybinds.cfg", std::ios::trunc);
    for (int i = 0; i < kKeybindCount; ++i) {
        kf << kKeybinds[i].id << "=" << g_cfg.keys[i] << "\n";
    }
}

void save_settings_and_ini() {
    std::error_code ec;
    fs::create_directories(g_user_dir, ec);
    if (g_cfg.remember) {
        std::ofstream sf(g_user_dir / "settings.cfg", std::ios::trunc);
        sf << "game_dir=" << g_cfg.game_dir << "\n"
           << "preset=" << g_cfg.preset << "\n"
           << "window_mode=" << g_cfg.window_mode << "\n"
           << "resolution=" << g_cfg.resolution << "\n"
           << "fps_limit=" << g_cfg.fps_limit << "\n"
           << "aniso=" << g_cfg.aniso << "\n"
           << "gpu_index=" << g_cfg.gpu_index << "\n"
           << "lang=" << g_cfg.lang << "\n"
           << "fsr1=" << (g_cfg.fsr1 ? 1 : 0) << "\n"
           << "rcas=" << (g_cfg.rcas ? 1 : 0) << "\n"
           << "vsync=" << (g_cfg.vsync ? 1 : 0) << "\n"
           << "low_mem=" << (g_cfg.low_mem ? 1 : 0) << "\n"
           << "hud=" << (g_cfg.hud ? 1 : 0) << "\n"
           << "vibration=" << (g_cfg.vibration ? 1 : 0) << "\n";
        for (const auto& [tid, fl] : g_cfg.cheat_flags_by_tid) {
            sf << "cheats_" << tid << "=" << (fl & 0x7) << "\n";
        }
        for (const auto& [tid, dir] : g_cfg.dlc_dir_by_tid) {
            if (!dir.empty()) sf << "dlc_dir_" << tid << "=" << dir << "\n";
        }
        for (const auto& [tid, dis] : g_cfg.dlc_disabled_by_tid) {
            if (!dis.empty()) sf << "dlc_disabled_" << tid << "=" << join_csv_set(dis) << "\n";
        }
        for (const auto& [tid, dir] : g_cfg.patch_dir_by_tid) {
            if (!dir.empty()) sf << "patch_dir_" << tid << "=" << dir << "\n";
        }
        for (const auto& [tid, dis] : g_cfg.patch_disabled_by_tid) {
            if (!dis.empty()) sf << "patch_disabled_" << tid << "=" << join_csv_set(dis) << "\n";
        }
        for (const auto& [tid, on] : g_cfg.goldhen_enabled_by_tid) {
            if (!on.empty()) sf << "goldhen_on_" << tid << "=" << join_csv_set(on) << "\n";
        }
        save_keybinds();
    }
    // Always write yukimura.ini for yukimura-core.exe
    std::ofstream ini(g_user_dir / "yukimura.ini", std::ios::trunc);
    ini << "display_mode=" << kWindowModeKeys[std::clamp(g_cfg.window_mode, 0, 2)] << "\n"
        << "render_resolution=" << kResKeys[std::clamp(g_cfg.resolution, 0, 5)] << "\n"
        << "vsync=" << (g_cfg.vsync ? 1 : 0) << "\n"
        << "fps_limit=" << g_cfg.fps_limit << "\n"
        << "anisotropy=" << g_cfg.aniso << "\n"
        << "fsr1=" << (g_cfg.fsr1 ? 1 : 0) << "\n"
        << "rcas=" << (g_cfg.rcas ? 1 : 0) << "\n"
        << "show_fps=" << (g_cfg.hud ? 1 : 0) << "\n"
        << "overlay_corner=0\n"
        << "vibration=" << (g_cfg.vibration ? 100 : 0) << "\n"
        << "upscaler=off\n"
        << "jitter=0\n"
        << "object_motion=0\n"
        << "gpu_id=" << g_cfg.gpu_index << "\n";
}

// ---- Win32 Folder Picker (Modern Vista+ IFileOpenDialog) ----
std::wstring pick_folder_dialog(HWND owner, const std::wstring& initial) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dlg->SetTitle(Lstr(L"选择 PS4 游戏数据目录 (CUSA04918 / CUSA04243)",
                           L"選擇 PS4 遊戲資料目錄 (CUSA04918 / CUSA04243)",
                           L"Select PS4 Game Data Folder (CUSA04918 / CUSA04243)"));
        if (!initial.empty()) {
            IShellItem* init_item = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(&init_item)))) {
                dlg->SetFolder(init_item);
                init_item->Release();
            }
        }
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return result;
}

std::wstring pick_pkg_file_dialog(HWND owner) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        dlg->SetTitle(Lstr(L"选择 PS4 补丁 / 更新包 (.pkg)",
                           L"選擇 PS4 補丁 / 更新包 (.pkg)",
                           L"Select PS4 Patch / Update Package (.pkg)"));
        COMDLG_FILTERSPEC filters[] = {
            {L"PS4 Package (*.pkg)", L"*.pkg"},
            {L"All Files (*.*)", L"*.*"},
        };
        dlg->SetFileTypes(2, filters);
        dlg->SetFileTypeIndex(1);
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return result;
}
std::string vk_to_sdl_name(WPARAM vk, LPARAM lparam) {
    UINT scan = (lparam >> 16) & 0xffu;
    bool ext = (lparam & (1 << 24)) != 0;
    if (vk == VK_SHIFT) {
        UINT mapped = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
        return (mapped == VK_RSHIFT) ? "Right Shift" : "Left Shift";
    }
    if (vk == VK_CONTROL) return ext ? "Right Ctrl" : "Left Ctrl";
    if (vk == VK_MENU) return ext ? "Right Alt" : "Left Alt";
    if (vk >= 'A' && vk <= 'Z') return std::string(1, char(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, char(vk));
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(int(vk - VK_F1 + 1));
    switch (vk) {
    case VK_SPACE: return "Space";
    case VK_RETURN: return "Return";
    case VK_ESCAPE: return "Escape";
    case VK_TAB: return "Tab";
    case VK_BACK: return "Backspace";
    case VK_UP: return "Up";
    case VK_DOWN: return "Down";
    case VK_LEFT: return "Left";
    case VK_RIGHT: return "Right";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "PageUp";
    case VK_NEXT: return "PageDown";
    case VK_DELETE: return "Delete";
    case VK_OEM_MINUS: return "-";
    case VK_OEM_PLUS: return "=";
    case VK_OEM_4: return "[";
    case VK_OEM_6: return "]";
    case VK_OEM_1: return ";";
    case VK_OEM_7: return "'";
    case VK_OEM_COMMA: return ",";
    case VK_OEM_PERIOD: return ".";
    case VK_OEM_2: return "/";
    case VK_OEM_5: return "\\";
    case VK_OEM_3: return "`";
    default: return {};
    }
}

// ---- DPI & Fonts ----
float g_dpi_scale = 1.0f;
HFONT g_font_ui = nullptr;
HFONT g_font_title = nullptr;
HFONT g_font_small = nullptr;
HICON g_app_icon_big = nullptr;
HICON g_app_icon_small = nullptr;
HBRUSH g_br_white = nullptr;
HBRUSH g_br_face = nullptr;

int S(int px) { return int(px * g_dpi_scale + 0.5f); }

void create_fonts_for_dpi(UINT dpi) {
    g_dpi_scale = float(dpi) / 96.0f;
    if (g_font_ui) DeleteObject(g_font_ui);
    if (g_font_title) DeleteObject(g_font_title);
    if (g_font_small) DeleteObject(g_font_small);
    const wchar_t* face = L"Microsoft YaHei UI";
    g_font_ui = CreateFontW(-MulDiv(9, int(dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, face);
    g_font_title = CreateFontW(-MulDiv(13, int(dpi), 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, face);
    g_font_small = CreateFontW(-MulDiv(8, int(dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, face);
}

void set_font(HWND h, HFONT f) { SendMessageW(h, WM_SETFONT, WPARAM(f), TRUE); }

// ---- Native Win32 Keybind Editor Modal Window (1:1 Mac Port PS4KeybindEditor) ----
struct KeybindModalState {
    HWND hwnd = nullptr;
    HWND scroll_panel = nullptr;
    HWND key_btns[kKeybindCount] = {};
    int capturing = -1;
    int scroll_y = 0;
    int content_h = 0;
    int view_h = 0;
    bool done = false;
};

static KeybindModalState* g_kb_state = nullptr;

void kb_refresh_buttons(KeybindModalState* st) {
    for (int i = 0; i < kKeybindCount; ++i) {
        if (!st->key_btns[i]) continue;
        if (i == st->capturing) {
            SetWindowTextW(st->key_btns[i], Lstr(L"请按键… (再点取消)", L"請按鍵… (再點取消)", L"Press a key… (click to cancel)"));
        } else {
            std::wstring label = (g_cfg.keys[i] == "None" || g_cfg.keys[i].empty())
                ? std::wstring(Lstr(L"未绑定", L"未綁定", L"Unbound"))
                : to_wide(g_cfg.keys[i]);
            SetWindowTextW(st->key_btns[i], label.c_str());
        }
    }
}

void kb_scroll_to(KeybindModalState* st, int new_y) {
    int max_y = std::max(0, st->content_h - st->view_h);
    new_y = std::clamp(new_y, 0, max_y);
    int dy = st->scroll_y - new_y;
    if (dy != 0) {
        st->scroll_y = new_y;
        ScrollWindowEx(st->scroll_panel, 0, dy, nullptr, nullptr, nullptr, nullptr, SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
        SCROLLINFO si{}; si.cbSize = sizeof(si); si.fMask = SIF_POS; si.nPos = new_y;
        SetScrollInfo(st->scroll_panel, SB_VERT, &si, TRUE);
    }
}

LRESULT CALLBACK kb_scroll_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = g_kb_state;
    switch (msg) {
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(g_br_white);
    }
    case WM_VSCROLL: {
        if (!st) break;
        int y = st->scroll_y;
        switch (LOWORD(wp)) {
        case SB_LINEUP: y -= S(32); break;
        case SB_LINEDOWN: y += S(32); break;
        case SB_PAGEUP: y -= st->view_h; break;
        case SB_PAGEDOWN: y += st->view_h; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO si{}; si.cbSize = sizeof(si); si.fMask = SIF_TRACKPOS;
            GetScrollInfo(hwnd, SB_VERT, &si);
            y = si.nTrackPos;
            break;
        }
        }
        kb_scroll_to(st, y);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (st) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            kb_scroll_to(st, st->scroll_y - (delta / WHEEL_DELTA) * S(40));
            return 0;
        }
        break;
    }
    case WM_COMMAND: {
        if (!st) break;
        int id = LOWORD(wp);
        if (id >= 2000 && id < 2000 + kKeybindCount) {
            int idx = id - 2000;
            st->capturing = (st->capturing == idx) ? -1 : idx;
            kb_refresh_buttons(st);
            SetFocus(st->hwnd);
            return 0;
        }
        if (id >= 2100 && id < 2100 + kKeybindCount) {
            int idx = id - 2100;
            st->capturing = -1;
            g_cfg.keys[idx] = "None";
            save_keybinds();
            kb_refresh_buttons(st);
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK kb_win_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = g_kb_state;
    switch (msg) {
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, GetSysColor(COLOR_GRAYTEXT));
        return reinterpret_cast<LRESULT>(g_br_face);
    }
    case WM_MOUSEWHEEL:
        if (st && st->scroll_panel) return SendMessageW(st->scroll_panel, msg, wp, lp);
        break;
    case WM_COMMAND: {
        if (!st) break;
        int id = LOWORD(wp);
        if (id == 2201) { // Reset Defaults
            st->capturing = -1;
            g_cfg.reset_keys();
            save_keybinds();
            kb_refresh_buttons(st);
            return 0;
        }
        if (id == 2202 || id == IDOK || id == IDCANCEL) {
            st->done = true;
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void show_keybind_editor(HWND parent) {
    static bool registered = false;
    HINSTANCE hi = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kb_win_proc; wc.hInstance = hi;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_br_face;
        wc.lpszClassName = L"YukimuraKeybindWin";
        wc.hIcon = g_app_icon_big; wc.hIconSm = g_app_icon_small;
        RegisterClassExW(&wc);

        WNDCLASSEXW sc{}; sc.cbSize = sizeof(sc);
        sc.lpfnWndProc = kb_scroll_proc; sc.hInstance = hi;
        sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        sc.hbrBackground = g_br_white;
        sc.lpszClassName = L"YukimuraKeybindScroll";
        RegisterClassExW(&sc);
        registered = true;
    }

    KeybindModalState st;
    g_kb_state = &st;

    const int W = S(540), H = S(560);
    RECT pr{}; GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - W) / 2;
    int y = pr.top + (pr.bottom - pr.top - H) / 2;

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT rc{0, 0, W, H};
    AdjustWindowRectEx(&rc, style, FALSE, WS_EX_DLGMODALFRAME);
    st.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"YukimuraKeybindWin",
                              Lstr(L"自定义键盘按键映射", L"自訂鍵盤按鍵映射", L"Customize Keyboard Bindings"),
                              style, x, y, rc.right - rc.left, rc.bottom - rc.top,
                              parent, nullptr, hi, nullptr);

    HWND hint = CreateWindowExW(0, L"STATIC",
        Lstr(L"点击右侧按键按钮后，直接按下键盘上的任意键即可完成绑定（支持左/右 Shift、Ctrl、Alt、鼠标右键/中键）。修改立即生效并自动保存。\n移动左摇杆默认 W/A/S/D，视角右摇杆默认 方向键 / 鼠标。",
             L"點擊右側按鍵按鈕後，直接按下鍵盤上的任意鍵即可完成綁定（支援左/右 Shift、Ctrl、Alt、滑鼠右鍵/中鍵）。修改立即生效並自動儲存。\n移動左類比預設 W/A/S/D，視角右類比預設 方向鍵 / 滑鼠。",
             L"Click any key button and press a key (supports Left/Right Shift, Ctrl, Alt, Mouse Right/Middle). Changes are saved automatically.\nLeft stick: WASD; Right stick: Arrow keys / Mouse."),
        WS_CHILD | WS_VISIBLE, S(18), S(12), W - S(36), S(54), st.hwnd, nullptr, hi, nullptr);
    set_font(hint, g_font_small);

    st.view_h = H - S(132);
    st.scroll_panel = CreateWindowExW(WS_EX_CLIENTEDGE, L"YukimuraKeybindScroll", L"",
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
                                      S(18), S(70), W - S(36), st.view_h, st.hwnd, nullptr, hi, nullptr);

    const int row_h = S(34);
    st.content_h = kKeybindCount * row_h + S(12);
    int panel_w = W - S(36) - GetSystemMetrics(SM_CXVSCROLL) - S(6);

    for (int i = 0; i < kKeybindCount; ++i) {
        int ry = S(6) + i * row_h;
        HWND lbl = CreateWindowExW(0, L"STATIC", Lstr(kKeybinds[i].label_zhs, kKeybinds[i].label_zht, kKeybinds[i].label_en),
                                   WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                                   S(10), ry, S(235), S(26), st.scroll_panel, nullptr, hi, nullptr);
        set_font(lbl, g_font_ui);

        HWND btn = CreateWindowExW(0, L"BUTTON", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   panel_w - S(226), ry, S(184), S(26), st.scroll_panel,
                                   HMENU(INT_PTR(2000 + i)), hi, nullptr);
        set_font(btn, g_font_ui);
        st.key_btns[i] = btn;

        HWND clr = CreateWindowExW(0, L"BUTTON", L"×",
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   panel_w - S(36), ry, S(28), S(26), st.scroll_panel,
                                   HMENU(INT_PTR(2100 + i)), hi, nullptr);
        set_font(clr, g_font_ui);
    }

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0; si.nMax = st.content_h; si.nPage = UINT(st.view_h); si.nPos = 0;
    SetScrollInfo(st.scroll_panel, SB_VERT, &si, TRUE);

    HWND reset_btn = CreateWindowExW(0, L"BUTTON", Lstr(L"恢复默认", L"恢復預設", L"Reset Defaults"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(18), H - S(46), S(120), S(32), st.hwnd, HMENU(2201), hi, nullptr);
    set_font(reset_btn, g_font_ui);

    HWND done_btn = CreateWindowExW(0, L"BUTTON", Lstr(L"完成", L"完成", L"Done"),
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                    W - S(118), H - S(46), S(100), S(32), st.hwnd, HMENU(2202), hi, nullptr);
    set_font(done_btn, g_font_ui);

    kb_refresh_buttons(&st);
    EnableWindow(parent, FALSE);
    ShowWindow(st.hwnd, SW_SHOW);
    UpdateWindow(st.hwnd);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (st.capturing >= 0) {
            if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
                std::string kname = vk_to_sdl_name(msg.wParam, msg.lParam);
                if (!kname.empty()) {
                    g_cfg.keys[st.capturing] = kname;
                    save_keybinds();
                    st.capturing = -1;
                    kb_refresh_buttons(&st);
                    continue;
                }
            } else if (msg.message == WM_RBUTTONDOWN || msg.message == WM_MBUTTONDOWN) {
                g_cfg.keys[st.capturing] = (msg.message == WM_RBUTTONDOWN) ? "Mouse Right" : "Mouse Middle";
                save_keybinds();
                st.capturing = -1;
                kb_refresh_buttons(&st);
                continue;
            }
        }
        if (!IsDialogMessageW(st.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(parent, TRUE);
    DestroyWindow(st.hwnd);
    SetForegroundWindow(parent);
    g_kb_state = nullptr;
}

// ---- Win32 File Picker for GoldHEN JSON ----
std::wstring pick_json_file_dialog(HWND owner, const std::wstring& initial) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        COMDLG_FILTERSPEC spec[] = {
            {L"GoldHEN Cheat JSON (*.json)", L"*.json"},
            {L"All Files (*.*)", L"*.*"}
        };
        dlg->SetFileTypes(2, spec);
        dlg->SetTitle(Lstr(L"选择 GoldHEN 金手指文件 (*.json)", L"選擇 GoldHEN 金手指檔案 (*.json)", L"Select GoldHEN Cheat File (*.json)"));
        if (!initial.empty()) {
            IShellItem* init_item = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(&init_item)))) {
                dlg->SetFolder(init_item);
                init_item->Release();
            }
        }
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return result;
}

// ---- Native Win32 Cheats Manager Dialog (CUSA04918 / CUSA04243) ----
struct CheatDlgState {
    HWND hwnd = nullptr;
    HWND chk[3] = {};
    HWND lv = nullptr;
    HWND lbl_info = nullptr;
    std::string tid;
    fs::path cheats_dir;
    std::vector<yukimura::GoldHenMod> mods;
    bool done = false;
    bool accepted = false;
};
static CheatDlgState* g_ch_state = nullptr;

enum {
    ID_CH_C0 = 3101, ID_CH_C1, ID_CH_C2, ID_CH_LV,
    ID_CH_IMPORT, ID_CH_OPEN_DIR, ID_CH_OK, ID_CH_CANCEL
};

void cheat_dlg_refresh_mods(CheatDlgState* st) {
    ListView_DeleteAllItems(st->lv);
    st->mods = yukimura::scan_goldhen_cheats(st->cheats_dir, st->tid);
    const auto& on_set = g_cfg.goldhen_enabled_by_tid[st->tid];
    for (int i = 0; i < int(st->mods.size()); ++i) {
        const auto& m = st->mods[i];
        std::wstring wname = to_wide(m.name);
        std::wstring wfile = to_wide(m.source_file);
        std::wstring wver = to_wide(m.version.empty() ? "01.00" : m.version);
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = i;
        lvi.pszText = wname.data();
        ListView_InsertItem(st->lv, &lvi);
        ListView_SetItemText(st->lv, i, 1, wfile.data());
        ListView_SetItemText(st->lv, i, 2, wver.data());
        ListView_SetCheckState(st->lv, i, on_set.count(m.uid) ? TRUE : FALSE);
    }
    if (st->mods.empty()) {
        SetWindowTextW(st->lbl_info, Lstr(
            L"提示：官方 GoldHEN 仓库暂未收录 CUSA04918/CUSA04243 JSON，可直接使用上方 3 项内置作弊，或点击「导入 GoldHEN JSON…」载入第三方金手指。",
            L"提示：官方 GoldHEN 倉庫暫未收錄 CUSA04918/CUSA04243 JSON，可直接使用上方 3 項內建作弊，或點擊「匯入 GoldHEN JSON…」載入第三方金手指。",
            L"Note: Official GoldHEN repo has no CUSA04918/CUSA04243 JSON yet. Use the 3 built-in cheats above or import any third-party GoldHEN .json file."));
    } else {
        std::wstring msg = Lstr(L"已加载 GoldHEN JSON 扩展项：", L"已載入 GoldHEN JSON 擴充項：", L"Loaded GoldHEN JSON mods: ") +
                           std::to_wstring(st->mods.size());
        SetWindowTextW(st->lbl_info, msg.c_str());
    }
}

LRESULT CALLBACK cheat_dlg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CTLCOLORSTATIC) {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(g_br_face);
    }
    if (msg == WM_COMMAND && g_ch_state) {
        int id = LOWORD(wp);
        if (id == ID_CH_IMPORT) {
            std::error_code ec;
            fs::create_directories(g_ch_state->cheats_dir, ec);
            std::wstring picked = pick_json_file_dialog(hwnd, g_ch_state->cheats_dir.wstring());
            if (!picked.empty()) {
                fs::path src(picked);
                fs::path dst = g_ch_state->cheats_dir / src.filename();
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
                cheat_dlg_refresh_mods(g_ch_state);
            }
            return 0;
        }
        if (id == ID_CH_OPEN_DIR) {
            std::error_code ec;
            fs::create_directories(g_ch_state->cheats_dir, ec);
            ShellExecuteW(hwnd, L"open", g_ch_state->cheats_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_CH_OK || id == IDOK) {
            uint32_t fl = 0;
            for (int i = 0; i < 3; ++i) {
                if (SendMessageW(g_ch_state->chk[i], BM_GETCHECK, 0, 0) == BST_CHECKED) fl |= (1u << i);
            }
            g_cfg.cheat_flags_by_tid[g_ch_state->tid] = fl;
            std::set<std::string> on_set;
            for (int i = 0; i < int(g_ch_state->mods.size()); ++i) {
                if (ListView_GetCheckState(g_ch_state->lv, i)) on_set.insert(g_ch_state->mods[i].uid);
            }
            g_cfg.goldhen_enabled_by_tid[g_ch_state->tid] = std::move(on_set);
            save_settings_and_ini();
            g_ch_state->accepted = true;
            g_ch_state->done = true;
            return 0;
        }
        if (id == ID_CH_CANCEL || id == IDCANCEL) {
            g_ch_state->done = true;
            return 0;
        }
    }
    if (msg == WM_CLOSE && g_ch_state) { g_ch_state->done = true; return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void show_cheats_dialog(HWND parent) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = cheat_dlg_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_br_face;
        wc.lpszClassName = L"YukimuraCheatsDlg";
        RegisterClassExW(&wc);
        reg = true;
    }
    CheatDlgState st;
    st.tid = active_title_id();
    st.cheats_dir = get_cheats_dir_for_tid(st.tid);
    g_ch_state = &st;

    const int W = S(580), H = S(420);
    RECT pr{}; GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - W) / 2;
    int y = pr.top + (pr.bottom - pr.top - H) / 2;
    std::wstring title = Lstr(L"作弊选项 · ", L"作弊選項 · ", L"Cheats · ") + to_wide(st.tid) + L" (v01.00)";

    st.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"YukimuraCheatsDlg", title.c_str(),
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                              x, y, W, H, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    HINSTANCE hi = GetModuleHandleW(nullptr);

    HWND h1 = CreateWindowExW(0, L"STATIC",
        Lstr(L"内置原生作弊（已验证支持 CUSA04918 / CUSA04243）：",
             L"內建原生作弊（已驗證支援 CUSA04918 / CUSA04243）：",
             L"Built-in Verified Cheats (CUSA04918 / CUSA04243):"),
        WS_CHILD | WS_VISIBLE, S(16), S(14), W - S(32), S(20), st.hwnd, nullptr, hi, nullptr);
    set_font(h1, g_font_ui);

    const wchar_t* cnames[3] = {
        Lstr(L"武心不减（受击与倒计时均不掉武心与等级）", L"武心不減（受擊與倒數計時均不掉武心與等級）", L"Bushin Gauge Won't Decrease (No Drain / No Drop)"),
        Lstr(L"武心 10 倍快速蓄力（攻击迅速升至 陸 级）", L"武心 10 倍快速蓄力（攻擊迅速升至 陸 級）", L"Bushin Gauge x10 Gain (Fast Lv.6)"),
        Lstr(L"战极驱动不消耗次数（Sengoku Drive Stock 不减）", L"戰極驅動不消耗次數（Sengoku Drive Stock 不減）", L"Sengoku Drive Stock Won't Decrease"),
    };
    uint32_t cur_fl = g_cfg.cheat_flags_by_tid[st.tid];
    for (int i = 0; i < 3; ++i) {
        st.chk[i] = CreateWindowExW(0, L"BUTTON", cnames[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                    S(24), S(40 + i * 26), W - S(48), S(22), st.hwnd, HMENU(INT_PTR(ID_CH_C0 + i)), hi, nullptr);
        set_font(st.chk[i], g_font_ui);
        SendMessageW(st.chk[i], BM_SETCHECK, (cur_fl & (1u << i)) ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    HWND h2 = CreateWindowExW(0, L"STATIC",
        (Lstr(L"GoldHEN JSON 外部金手指（", L"GoldHEN JSON 外部金手指（", L"External GoldHEN JSON Cheats (") + to_wide(st.tid) + L")").c_str(),
        WS_CHILD | WS_VISIBLE, S(16), S(126), W - S(32), S(20), st.hwnd, nullptr, hi, nullptr);
    set_font(h2, g_font_ui);

    st.lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                            S(16), S(150), W - S(32), S(155), st.hwnd, HMENU(ID_CH_LV), hi, nullptr);
    ListView_SetExtendedListViewStyle(st.lv, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    set_font(st.lv, g_font_ui);

    LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH;
    std::wstring c0 = Lstr(L"金手指名称", L"金手指名稱", L"Cheat Mod");
    std::wstring c1 = Lstr(L"来源文件", L"來源檔案", L"JSON File");
    std::wstring c2 = Lstr(L"版本", L"版本", L"Ver");
    col.pszText = c0.data(); col.cx = S(280); ListView_InsertColumn(st.lv, 0, &col);
    col.pszText = c1.data(); col.cx = S(175); ListView_InsertColumn(st.lv, 1, &col);
    col.pszText = c2.data(); col.cx = S(65);  ListView_InsertColumn(st.lv, 2, &col);

    st.lbl_info = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                  S(16), S(312), W - S(32), S(32), st.hwnd, nullptr, hi, nullptr);
    set_font(st.lbl_info, g_font_small);

    HWND b_imp = CreateWindowExW(0, L"BUTTON", Lstr(L"导入 GoldHEN JSON…", L"匯入 GoldHEN JSON…", L"Import JSON…"),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 S(16), H - S(68), S(148), S(28), st.hwnd, HMENU(ID_CH_IMPORT), hi, nullptr);
    HWND b_dir = CreateWindowExW(0, L"BUTTON", Lstr(L"打开作弊目录", L"開啟作弊目錄", L"Open Folder"),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 S(172), H - S(68), S(112), S(28), st.hwnd, HMENU(ID_CH_OPEN_DIR), hi, nullptr);
    HWND b_ok  = CreateWindowExW(0, L"BUTTON", Lstr(L"确定", L"確定", L"OK"),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                 W - S(196), H - S(68), S(86), S(28), st.hwnd, HMENU(ID_CH_OK), hi, nullptr);
    HWND b_can = CreateWindowExW(0, L"BUTTON", Lstr(L"取消", L"取消", L"Cancel"),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 W - S(102), H - S(68), S(86), S(28), st.hwnd, HMENU(ID_CH_CANCEL), hi, nullptr);
    set_font(b_imp, g_font_ui); set_font(b_dir, g_font_ui); set_font(b_ok, g_font_ui); set_font(b_can, g_font_ui);

    cheat_dlg_refresh_mods(&st);
    EnableWindow(parent, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(st.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(parent, TRUE);
    DestroyWindow(st.hwnd);
    SetForegroundWindow(parent);
    g_ch_state = nullptr;
}

// ---- Native Win32 DLC Manager Dialog (CUSA04918 / CUSA04243) ----
struct DlcDlgState {
    HWND hwnd = nullptr;
    HWND edit_dir = nullptr;
    HWND lv = nullptr;
    HWND lbl_sum = nullptr;
    std::string tid;
    fs::path dlc_dir;
    std::vector<yukimura::DlcEntry> entries;
    bool done = false;
};
static DlcDlgState* g_dlc_state = nullptr;

enum { ID_DLC_DIR = 3201, ID_DLC_LV, ID_DLC_CHOOSE, ID_DLC_OPEN, ID_DLC_REFRESH, ID_DLC_CLOSE };

void dlc_dlg_save_checks(DlcDlgState* st) {
    std::set<std::string> dis;
    for (int i = 0; i < int(st->entries.size()); ++i) {
        if (st->entries[i].valid && !ListView_GetCheckState(st->lv, i)) {
            dis.insert(st->entries[i].label);
        }
    }
    g_cfg.dlc_disabled_by_tid[st->tid] = std::move(dis);
    save_settings_and_ini();
}

void dlc_dlg_refresh(DlcDlgState* st) {
    SetWindowTextW(st->edit_dir, st->dlc_dir.wstring().c_str());
    ListView_DeleteAllItems(st->lv);
    st->entries = yukimura::scan_dlc_dir(st->dlc_dir, st->tid);
    const auto& dis = g_cfg.dlc_disabled_by_tid[st->tid];
    int enabled_cnt = 0, invalid_cnt = 0;
    for (int i = 0; i < int(st->entries.size()); ++i) {
        const auto& e = st->entries[i];
        bool is_on = e.valid && !dis.count(e.label);
        if (is_on) ++enabled_cnt;
        else if (!e.valid) ++invalid_cnt;
        std::wstring c0 = to_wide(e.valid ? e.label : e.folder_name);
        std::wstring c1 = to_wide(e.title);
        std::wstring c2 = to_wide(e.content_id);
        std::wstring c3 = e.valid
            ? (is_on ? Lstr(L"就绪", L"就緒", L"Ready") : Lstr(L"已禁用", L"已停用", L"Disabled"))
            : (Lstr(L"不匹配: ", L"不符: ", L"Check: ") + to_wide(e.error));
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = i;
        lvi.pszText = c0.data();
        ListView_InsertItem(st->lv, &lvi);
        ListView_SetItemText(st->lv, i, 1, c1.data());
        ListView_SetItemText(st->lv, i, 2, c2.data());
        ListView_SetItemText(st->lv, i, 3, c3.data());
        ListView_SetCheckState(st->lv, i, is_on ? TRUE : FALSE);
    }
    if (st->entries.empty()) {
        std::wstring msg = to_wide(st->tid) + Lstr(
            L"：当前目录未检测到解包 DLC（将含 sce_sys\\param.sfo 的 DLC 文件夹放入此目录即可）。",
            L"：目前目錄未偵測到解包 DLC（將含 sce_sys\\param.sfo 的 DLC 資料夾放入此目錄即可）。",
            L": No extracted DLC found here (place unpacked DLC folders containing sce_sys\\param.sfo here).");
        SetWindowTextW(st->lbl_sum, msg.c_str());
    } else {
        std::wstring msg = to_wide(st->tid) + Lstr(L"：已启用 ", L"：已啟用 ", L": ") + std::to_wstring(enabled_cnt) +
                           Lstr(L" 项 DLC（共 ", L" 項 DLC（共 ", L" enabled (") + std::to_wstring(st->entries.size()) +
                           Lstr(L" 项，", L" 項，", L" total, ") + std::to_wstring(invalid_cnt) +
                           Lstr(L" 项不匹配/无效）", L" 項不符/無效）", L" invalid)");
        SetWindowTextW(st->lbl_sum, msg.c_str());
    }
}

LRESULT CALLBACK dlc_dlg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CTLCOLORSTATIC) {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(g_br_face);
    }
    if (msg == WM_COMMAND && g_dlc_state) {
        int id = LOWORD(wp);
        if (id == ID_DLC_CHOOSE) {
            std::wstring chosen = pick_folder_dialog(hwnd, g_dlc_state->dlc_dir.wstring());
            if (!chosen.empty()) {
                fs::path p(chosen);
                std::error_code ec;
                if (fs::is_regular_file(p / "sce_sys" / "param.sfo", ec)) p = p.parent_path();
                g_dlc_state->dlc_dir = p;
                g_cfg.dlc_dir_by_tid[g_dlc_state->tid] = to_utf8(p.wstring());
                save_settings_and_ini();
                dlc_dlg_refresh(g_dlc_state);
            }
            return 0;
        }
        if (id == ID_DLC_OPEN) {
            std::error_code ec;
            fs::create_directories(g_dlc_state->dlc_dir, ec);
            ShellExecuteW(hwnd, L"open", g_dlc_state->dlc_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_DLC_REFRESH) {
            dlc_dlg_save_checks(g_dlc_state);
            dlc_dlg_refresh(g_dlc_state);
            return 0;
        }
        if (id == ID_DLC_CLOSE || id == IDOK || id == IDCANCEL) {
            dlc_dlg_save_checks(g_dlc_state);
            g_dlc_state->done = true;
            return 0;
        }
    }
    if (msg == WM_CLOSE && g_dlc_state) {
        dlc_dlg_save_checks(g_dlc_state);
        g_dlc_state->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void show_dlc_dialog(HWND parent) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = dlc_dlg_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_br_face;
        wc.lpszClassName = L"YukimuraDlcDlg";
        RegisterClassExW(&wc);
        reg = true;
    }
    DlcDlgState st;
    st.tid = active_title_id();
    st.dlc_dir = get_dlc_dir_for_tid(st.tid);
    g_dlc_state = &st;

    const int W = S(760), H = S(440);
    RECT pr{}; GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - W) / 2;
    int y = pr.top + (pr.bottom - pr.top - H) / 2;
    std::wstring title = Lstr(L"DLC 管理 · ", L"DLC 管理 · ", L"DLC Manager · ") + to_wide(st.tid);

    st.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"YukimuraDlcDlg", title.c_str(),
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                              x, y, W, H, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    HINSTANCE hi = GetModuleHandleW(nullptr);

    std::wstring hdr_t = to_wide(st.tid) + Lstr(L" 独立 DLC 目录：", L" 獨立 DLC 目錄：", L" DLC Folder:");
    HWND h1 = CreateWindowExW(0, L"STATIC", hdr_t.c_str(), WS_CHILD | WS_VISIBLE,
                              S(16), S(14), W - S(32), S(20), st.hwnd, nullptr, hi, nullptr);
    set_font(h1, g_font_ui);

    st.edit_dir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
                                  S(16), S(38), W - S(32), S(24), st.hwnd, HMENU(ID_DLC_DIR), hi, nullptr);
    set_font(st.edit_dir, g_font_ui);

    st.lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                            S(16), S(70), W - S(32), S(264), st.hwnd, HMENU(ID_DLC_LV), hi, nullptr);
    ListView_SetExtendedListViewStyle(st.lv, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    set_font(st.lv, g_font_ui);

    LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH;
    std::wstring c0 = L"Entitlement", c1 = Lstr(L"DLC 名称", L"DLC 名稱", L"DLC Name"),
                 c2 = L"Content ID", c3 = Lstr(L"状态", L"狀態", L"Status");
    col.pszText = c0.data(); col.cx = S(160); ListView_InsertColumn(st.lv, 0, &col);
    col.pszText = c1.data(); col.cx = S(195); ListView_InsertColumn(st.lv, 1, &col);
    col.pszText = c2.data(); col.cx = S(230); ListView_InsertColumn(st.lv, 2, &col);
    col.pszText = c3.data(); col.cx = S(125); ListView_InsertColumn(st.lv, 3, &col);

    st.lbl_sum = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                 S(16), S(340), W - S(32), S(22), st.hwnd, nullptr, hi, nullptr);
    set_font(st.lbl_sum, g_font_small);

    HWND b1 = CreateWindowExW(0, L"BUTTON", Lstr(L"选择目录…", L"選擇目錄…", L"Choose Folder…"),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                              S(16), H - S(68), S(112), S(28), st.hwnd, HMENU(ID_DLC_CHOOSE), hi, nullptr);
    HWND b2 = CreateWindowExW(0, L"BUTTON", Lstr(L"打开目录", L"開啟目錄", L"Open Folder"),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                              S(136), H - S(68), S(104), S(28), st.hwnd, HMENU(ID_DLC_OPEN), hi, nullptr);
    HWND b3 = CreateWindowExW(0, L"BUTTON", Lstr(L"刷新", L"重新整理", L"Refresh"),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                              S(248), H - S(68), S(82), S(28), st.hwnd, HMENU(ID_DLC_REFRESH), hi, nullptr);
    HWND b4 = CreateWindowExW(0, L"BUTTON", Lstr(L"完成", L"完成", L"Done"),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              W - S(108), H - S(68), S(92), S(28), st.hwnd, HMENU(ID_DLC_CLOSE), hi, nullptr);
    set_font(b1, g_font_ui); set_font(b2, g_font_ui); set_font(b3, g_font_ui); set_font(b4, g_font_ui);

    dlc_dlg_refresh(&st);
    EnableWindow(parent, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(st.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(parent, TRUE);
    DestroyWindow(st.hwnd);
    SetForegroundWindow(parent);
    g_dlc_state = nullptr;
}

// ---- Native Win32 Patch / Update Manager Dialog (.pkg & unpacked patches) ----
constexpr UINT WM_PATCH_PROGRESS = WM_APP + 20;
constexpr UINT WM_PATCH_DONE = WM_APP + 21;

struct PatchDlgState {
    HWND hwnd = nullptr;
    HWND edit_dir = nullptr;
    HWND lv = nullptr;
    HWND lbl_sum = nullptr;
    HWND btn_pkg = nullptr;
    HWND btn_folder = nullptr;
    HWND btn_remove = nullptr;
    HWND btn_open = nullptr;
    HWND btn_refresh = nullptr;
    HWND btn_close = nullptr;
    std::string tid;
    fs::path patch_dir;
    std::vector<ps4patch::PatchEntry> entries;
    bool syncing = false;
    bool busy = false;
    bool done = false;
};
static PatchDlgState* g_patch_state = nullptr;

enum {
    ID_PATCH_DIR = 3301, ID_PATCH_LV, ID_PATCH_IMPORT_PKG, ID_PATCH_IMPORT_FOLDER,
    ID_PATCH_REMOVE, ID_PATCH_OPEN, ID_PATCH_REFRESH, ID_PATCH_CLOSE
};

void patch_dlg_set_busy(PatchDlgState* st, bool busy) {
    st->busy = busy;
    HWND ctrls[] = {st->lv, st->btn_pkg, st->btn_folder, st->btn_remove, st->btn_open, st->btn_refresh, st->btn_close};
    for (HWND h : ctrls) if (h) EnableWindow(h, busy ? FALSE : TRUE);
}

void patch_dlg_save_checks(PatchDlgState* st) {
    if (!st || st->busy) return;
    std::set<std::string> dis;
    for (int i = 0; i < int(st->entries.size()); ++i) {
        if (st->entries[i].valid && !ListView_GetCheckState(st->lv, i)) {
            dis.insert(st->entries[i].folder_name);
        }
    }
    g_cfg.patch_disabled_by_tid[st->tid] = dis;
    save_settings_and_ini();
}

void patch_dlg_update_summary(PatchDlgState* st) {
    int enabled_cnt = 0, invalid_cnt = 0;
    const auto& dis = g_cfg.patch_disabled_by_tid[st->tid];
    for (const auto& pe : st->entries) {
        if (!pe.valid) invalid_cnt++;
        else if (!dis.count(pe.folder_name)) enabled_cnt++;
    }
    if (st->entries.empty()) {
        std::wstring msg = to_wide(st->tid) + Lstr(
            L"：尚未导入补丁。点击「导入 .pkg 补丁…」即可直接解包加载英文化等 PS4 更新补丁（不修改原版游戏目录）。",
            L"：尚未匯入補丁。點擊「匯入 .pkg 補丁…」即可直接解包載入英文化等 PS4 更新補丁（不修改原版遊戲目錄）。",
            L": No patches installed. Click 'Import .pkg...' to unpack PS4 update/translation .pkg patches (non-destructive).");
        SetWindowTextW(st->lbl_sum, msg.c_str());
    } else {
        std::wstring msg = to_wide(st->tid) + Lstr(L"：已启用 ", L"：已啟用 ", L": ") + std::to_wstring(enabled_cnt) +
                           Lstr(L" 项补丁（共 ", L" 項補丁（共 ", L" enabled (") + std::to_wstring(st->entries.size()) +
                           Lstr(L" 项，", L" 項，", L" total, ") + std::to_wstring(invalid_cnt) +
                           Lstr(L" 项无效）· 非破坏性覆盖挂载", L" 項無效）· 非破壞性覆蓋掛載", L" invalid) · Non-destructive overlay");
        SetWindowTextW(st->lbl_sum, msg.c_str());
    }
}

void patch_dlg_refresh(PatchDlgState* st) {
    st->syncing = true;
    st->patch_dir = get_patches_dir_for_tid(st->tid);
    SetWindowTextW(st->edit_dir, st->patch_dir.wstring().c_str());
    ListView_DeleteAllItems(st->lv);
    st->entries = ps4patch::scan_patches_dir(st->patch_dir, st->tid);

    const auto& dis = g_cfg.patch_disabled_by_tid[st->tid];
    for (int i = 0; i < int(st->entries.size()); ++i) {
        const auto& pe = st->entries[i];
        bool is_on = pe.valid && !dis.count(pe.folder_name);

        std::wstring c0 = to_wide(pe.title);
        std::wstring c1 = to_wide(pe.app_ver.empty() ? "-" : pe.app_ver);
        std::wstring c2 = std::to_wstring(pe.file_count);
        std::wstring c3 = pe.has_eboot
            ? Lstr(L"含 eboot", L"含 eboot", L"eboot+assets")
            : Lstr(L"仅资源", L"僅資源", L"Assets only");
        std::wstring c4 = pe.valid
            ? (is_on ? Lstr(L"已启用", L"已啟用", L"Enabled") : Lstr(L"已禁用", L"已停用", L"Disabled"))
            : (Lstr(L"无效: ", L"無效: ", L"Invalid: ") + to_wide(pe.error));

        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.pszText = c0.data();
        ListView_InsertItem(st->lv, &item);
        ListView_SetItemText(st->lv, i, 1, c1.data());
        ListView_SetItemText(st->lv, i, 2, c2.data());
        ListView_SetItemText(st->lv, i, 3, c3.data());
        ListView_SetItemText(st->lv, i, 4, c4.data());
        ListView_SetCheckState(st->lv, i, is_on ? TRUE : FALSE);
    }
    patch_dlg_update_summary(st);
    st->syncing = false;
}

struct PkgExtractOutcome {
    bool ok = false;
    bool into_dlc = false;
    std::string target_tid;
    std::string folder_name;
    std::string err;
};

LRESULT CALLBACK patch_dlg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CTLCOLORSTATIC) {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(g_br_face);
    }
    if (msg == WM_NOTIFY && g_patch_state && !g_patch_state->syncing && !g_patch_state->busy) {
        auto* hdr = reinterpret_cast<NMHDR*>(lp);
        if (hdr && hdr->idFrom == ID_PATCH_LV && hdr->code == LVN_ITEMCHANGED) {
            auto* nmlv = reinterpret_cast<NMLISTVIEW*>(lp);
            if ((nmlv->uChanged & LVIF_STATE) &&
                ((nmlv->uNewState & LVIS_STATEIMAGEMASK) != (nmlv->uOldState & LVIS_STATEIMAGEMASK))) {
                int idx = nmlv->iItem;
                if (idx >= 0 && idx < int(g_patch_state->entries.size())) {
                    const auto& pe = g_patch_state->entries[idx];
                    if (pe.valid) {
                        bool is_on = ListView_GetCheckState(g_patch_state->lv, idx) != FALSE;
                        if (is_on) g_cfg.patch_disabled_by_tid[g_patch_state->tid].erase(pe.folder_name);
                        else g_cfg.patch_disabled_by_tid[g_patch_state->tid].insert(pe.folder_name);
                        save_settings_and_ini();
                        std::wstring st_txt = is_on ? Lstr(L"已启用", L"已啟用", L"Enabled")
                                                    : Lstr(L"已禁用", L"已停用", L"Disabled");
                        g_patch_state->syncing = true;
                        ListView_SetItemText(g_patch_state->lv, idx, 4, st_txt.data());
                        g_patch_state->syncing = false;
                        patch_dlg_update_summary(g_patch_state);
                    }
                }
            }
        }
        return 0;
    }
    if (msg == WM_PATCH_PROGRESS && g_patch_state) {
        auto* text = reinterpret_cast<std::wstring*>(lp);
        if (text) {
            SetWindowTextW(g_patch_state->lbl_sum, text->c_str());
            delete text;
        }
        return 0;
    }
    if (msg == WM_PATCH_DONE && g_patch_state) {
        auto* out = reinterpret_cast<PkgExtractOutcome*>(lp);
        patch_dlg_set_busy(g_patch_state, false);
        if (out) {
            if (!out->ok) {
                MessageBoxW(hwnd,
                    (Lstr(L"解包 .pkg 失败：\n", L"解包 .pkg 失敗：\n", L"Failed to extract .pkg:\n") + to_wide(out->err)).c_str(),
                    Lstr(L"导入失败", L"匯入失敗", L"Import Failed"), MB_ICONERROR | MB_OK);
            } else if (out->into_dlc) {
                MessageBoxW(hwnd,
                    (Lstr(L"已将 DLC 包解包到 DLC 目录 (", L"已將 DLC 包解包到 DLC 目錄 (", L"Extracted DLC package into DLC folder (") +
                     to_wide(out->target_tid) + L" / " + to_wide(out->folder_name) +
                     Lstr(L")。\n请在「DLC 管理…」中启用。", L")。\n請在「DLC 管理…」中啟用。", L").\nEnable it in Manage DLC.")).c_str(),
                    Lstr(L"DLC 导入成功", L"DLC 匯入成功", L"DLC Imported"), MB_ICONINFORMATION | MB_OK);
            } else if (out->target_tid != g_patch_state->tid) {
                MessageBoxW(hwnd,
                    (Lstr(L"补丁已成功解包至 ", L"補丁已成功解包至 ", L"Patch extracted to ") + to_wide(out->target_tid) +
                     Lstr(L" 专属补丁目录。\n当您切换游戏目录至 ", L" 專屬補丁目錄。\n當您切換遊戲目錄至 ", L" patch folder.\nIt will activate automatically when you select a ") +
                     to_wide(out->target_tid) + Lstr(L" 版本时将自动生效。", L" 版本時將自動生效。", L" game folder.")).c_str(),
                    Lstr(L"补丁导入成功", L"補丁匯入成功", L"Patch Imported"), MB_ICONINFORMATION | MB_OK);
            } else {
                // Ensure newly imported patch is enabled
                g_cfg.patch_disabled_by_tid[g_patch_state->tid].erase(out->folder_name);
                save_settings_and_ini();
            }
            delete out;
        }
        patch_dlg_refresh(g_patch_state);
        return 0;
    }
    if (msg == WM_COMMAND && g_patch_state) {
        if (g_patch_state->busy) return 0;
        int id = LOWORD(wp);
        if (id == ID_PATCH_IMPORT_PKG) {
            std::wstring pkg_w = pick_pkg_file_dialog(hwnd);
            if (pkg_w.empty()) return 0;
            fs::path pkg_path(pkg_w);
            ps4patch::PkgSummary sum;
            std::string err;
            if (!ps4patch::inspect_pkg(pkg_path, sum, err)) {
                MessageBoxW(hwnd,
                    (Lstr(L"无法识别为有效的 PS4 .pkg 文件：\n", L"無法識別為有效的 PS4 .pkg 檔案：\n", L"Not a valid PS4 .pkg file:\n") + to_wide(err)).c_str(),
                    Lstr(L"无效的 PKG 文件", L"無效的 PKG 檔案", L"Invalid PKG"), MB_ICONWARNING | MB_OK);
                return 0;
            }
            std::string target_tid = !sum.title_id.empty() ? sum.title_id : g_patch_state->tid;
            bool into_dlc = sum.is_dlc;
            if (into_dlc) {
                int ans = MessageBoxW(hwnd,
                    (Lstr(L"检测到该 .pkg 是 DLC 包 (CATEGORY=ac，适用于 ", L"偵測到該 .pkg 是 DLC 包 (CATEGORY=ac，適用於 ", L"This .pkg is a DLC package (CATEGORY=ac, for ") +
                     to_wide(target_tid) +
                     Lstr(L")。\n是否直接解包到对应版本的 DLC 目录？", L")。\n是否直接解包到對應版本的 DLC 目錄？", L").\nExtract it into the DLC folder for this Title ID?")).c_str(),
                    Lstr(L"检测到 DLC 包", L"偵測到 DLC 包", L"DLC Package Detected"), MB_ICONQUESTION | MB_YESNO);
                if (ans != IDYES) return 0;
            } else if (!sum.title_id.empty() && sum.title_id != g_patch_state->tid) {
                int ans = MessageBoxW(hwnd,
                    (Lstr(L"该补丁适用于 ", L"該補丁適用於 ", L"This patch targets ") + to_wide(sum.title_id) +
                     Lstr(L"，而当前所选游戏目录为 ", L"，而目前所選遊戲目錄為 ", L", while your current game is ") + to_wide(g_patch_state->tid) +
                     Lstr(L"。\n是否仍将其解包保存到 ", L"。\n是否仍將其解包儲存至 ", L".\nExtract and save it into the ") + to_wide(sum.title_id) +
                     Lstr(L" 补丁目录中？", L" 補丁目錄中？", L" patches folder anyway?")).c_str(),
                    Lstr(L"版本不匹配提醒", L"版本不符提醒", L"Title ID Mismatch"), MB_ICONQUESTION | MB_YESNO);
                if (ans != IDYES) return 0;
            }

            std::string raw_name = pkg_path.stem().string();
            if (!sum.app_ver.empty() && raw_name.find(sum.app_ver) == std::string::npos) {
                raw_name += "_v" + sum.app_ver;
            }
            std::string folder_name = ps4patch::sanitize_folder_name(raw_name);
            fs::path dest_root = into_dlc ? get_dlc_dir_for_tid(target_tid) : get_patches_dir_for_tid(target_tid);
            fs::path dest_dir = dest_root / folder_name;

            patch_dlg_save_checks(g_patch_state);
            patch_dlg_set_busy(g_patch_state, true);
            SetWindowTextW(g_patch_state->lbl_sum,
                Lstr(L"正在解包 .pkg 补丁，请稍候…", L"正在解包 .pkg 補丁，請稍候…", L"Extracting .pkg patch, please wait…"));

            HWND dlg_hwnd = hwnd;
            std::thread([dlg_hwnd, pkg_path, dest_dir, target_tid, folder_name, into_dlc]() {
                auto* res = new PkgExtractOutcome();
                res->target_tid = target_tid;
                res->folder_name = folder_name;
                res->into_dlc = into_dlc;
                std::string serr;
                ps4patch::safe_remove_overlay_dir(dest_dir, serr);
                int last_pct = -1;
                res->ok = ps4patch::extract_pkg(
                    pkg_path, dest_dir,
                    [dlg_hwnd, &last_pct](const std::string& item, double frac) {
                        int pct = std::clamp(int(frac * 100.0), 0, 100);
                        if (pct != last_pct) {
                            last_pct = pct;
                            auto* msg = new std::wstring(
                                Lstr(L"正在解包 .pkg (", L"正在解包 .pkg (", L"Extracting .pkg (") +
                                std::to_wstring(pct) + L"%): " + to_wide(item));
                            PostMessageW(dlg_hwnd, WM_PATCH_PROGRESS, 0, LPARAM(msg));
                        }
                    },
                    res->err);
                if (!res->ok) {
                    std::string tmp;
                    ps4patch::safe_remove_overlay_dir(dest_dir, tmp);
                }
                PostMessageW(dlg_hwnd, WM_PATCH_DONE, 0, LPARAM(res));
            }).detach();
            return 0;
        }
        if (id == ID_PATCH_IMPORT_FOLDER) {
            std::wstring chosen = pick_folder_dialog(hwnd, L"");
            if (chosen.empty()) return 0;
            fs::path src(chosen);
            std::error_code ec;
            if (!fs::is_regular_file(src / "sce_sys" / "param.sfo", ec) &&
                !fs::is_directory(src / "nativePS4", ec) &&
                !fs::is_regular_file(src / "eboot.bin", ec)) {
                MessageBoxW(hwnd,
                    Lstr(L"所选文件夹中未找到 sce_sys\\param.sfo、nativePS4 目录或 eboot.bin。",
                         L"所選資料夾中未找到 sce_sys\\param.sfo、nativePS4 目錄或 eboot.bin。",
                         L"Selected folder does not contain sce_sys\\param.sfo, nativePS4/, or eboot.bin."),
                    Lstr(L"无效的补丁目录", L"無效的補丁目錄", L"Invalid Patch Folder"), MB_ICONWARNING | MB_OK);
                return 0;
            }
            std::string target_tid = g_patch_state->tid;
            ps4patch::SfoMeta sfo;
            std::string serr;
            if (ps4patch::read_sfo_file(src / "sce_sys" / "param.sfo", sfo, serr) && !sfo.title_id.empty()) {
                target_tid = sfo.title_id;
            }
            std::string fname = ps4patch::sanitize_folder_name(src.filename().string());
            fs::path dest_dir = get_patches_dir_for_tid(target_tid) / fname;
            if (fs::equivalent(src, dest_dir, ec)) {
                patch_dlg_refresh(g_patch_state);
                return 0;
            }
            if (!ps4patch::import_patch_folder(src, dest_dir, serr)) {
                MessageBoxW(hwnd, to_wide(serr).c_str(), Lstr(L"导入失败", L"匯入失敗", L"Import Failed"), MB_ICONERROR | MB_OK);
                return 0;
            }
            g_cfg.patch_disabled_by_tid[target_tid].erase(fname);
            save_settings_and_ini();
            patch_dlg_refresh(g_patch_state);
            return 0;
        }
        if (id == ID_PATCH_REMOVE) {
            int sel = ListView_GetNextItem(g_patch_state->lv, -1, LVNI_SELECTED);
            if (sel < 0 || sel >= int(g_patch_state->entries.size())) return 0;
            const auto& pe = g_patch_state->entries[sel];
            int ans = MessageBoxW(hwnd,
                (Lstr(L"确定要移除补丁「", L"確定要移除補丁「", L"Remove patch '") + to_wide(pe.title) +
                 Lstr(L"」吗？（仅删除已解包的补丁副本，不影响原版游戏目录）",
                      L"」嗎？（僅刪除已解包的補丁副本，不影響原版遊戲目錄）",
                      L"'? (Only deletes the unpacked patch copy; base game folder is untouched.)")).c_str(),
                Lstr(L"确认移除", L"確認移除", L"Confirm Remove"), MB_ICONQUESTION | MB_YESNO);
            if (ans != IDYES) return 0;
            std::string serr;
            ps4patch::safe_remove_overlay_dir(pe.folder_path, serr);
            g_cfg.patch_disabled_by_tid[g_patch_state->tid].erase(pe.folder_name);
            save_settings_and_ini();
            patch_dlg_refresh(g_patch_state);
            return 0;
        }
        if (id == ID_PATCH_OPEN) {
            std::error_code ec;
            fs::create_directories(g_patch_state->patch_dir, ec);
            ShellExecuteW(hwnd, L"open", g_patch_state->patch_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_PATCH_REFRESH) {
            patch_dlg_save_checks(g_patch_state);
            patch_dlg_refresh(g_patch_state);
            return 0;
        }
        if (id == ID_PATCH_CLOSE || id == IDOK || id == IDCANCEL) {
            patch_dlg_save_checks(g_patch_state);
            g_patch_state->done = true;
            return 0;
        }
    }
    if (msg == WM_CLOSE && g_patch_state) {
        if (g_patch_state->busy) return 0;
        patch_dlg_save_checks(g_patch_state);
        g_patch_state->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void show_patches_dialog(HWND parent) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = patch_dlg_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_br_face;
        wc.lpszClassName = L"YukimuraPatchDlg";
        RegisterClassExW(&wc);
        registered = true;
    }

    PatchDlgState st;
    st.tid = active_title_id();
    st.patch_dir = get_patches_dir_for_tid(st.tid);
    g_patch_state = &st;

    const int W = S(800), H = S(424);
    DWORD dlg_style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    RECT rc{0, 0, W, H};
    AdjustWindowRectEx(&rc, dlg_style, FALSE, WS_EX_DLGMODALFRAME);
    int win_w = rc.right - rc.left, win_h = rc.bottom - rc.top;
    RECT pr{}; GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - win_w) / 2;
    int y = pr.top + (pr.bottom - pr.top - win_h) / 2;
    std::wstring title = Lstr(L"补丁 / 更新管理 (.pkg) · ", L"補丁 / 更新管理 (.pkg) · ", L"Patch / Update Manager (.pkg) · ") + to_wide(st.tid);

    st.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"YukimuraPatchDlg", title.c_str(),
                              dlg_style, x, y, win_w, win_h, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    HINSTANCE hi = GetModuleHandleW(nullptr);

    std::wstring hdr_t = to_wide(st.tid) + Lstr(L" 独立补丁目录（支持导入 PS4 FPKG 更新包 .pkg，如英文化补丁）：",
                                                L" 獨立補丁目錄（支援匯入 PS4 FPKG 更新包 .pkg，如英文化補丁）：",
                                                L" Patches Folder (supports importing PS4 FPKG update .pkg, e.g. English translation patch):");
    HWND h1 = CreateWindowExW(0, L"STATIC", hdr_t.c_str(), WS_CHILD | WS_VISIBLE,
                              S(16), S(14), W - S(32), S(20), st.hwnd, nullptr, hi, nullptr);
    set_font(h1, g_font_ui);

    st.edit_dir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
                                  S(16), S(38), W - S(32), S(24), st.hwnd, HMENU(ID_PATCH_DIR), hi, nullptr);
    set_font(st.edit_dir, g_font_ui);

    st.lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                            S(16), S(70), W - S(32), S(276), st.hwnd, HMENU(ID_PATCH_LV), hi, nullptr);
    ListView_SetExtendedListViewStyle(st.lv, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    set_font(st.lv, g_font_ui);

    LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH;
    std::wstring c0 = Lstr(L"补丁名称", L"補丁名稱", L"Patch Name"),
                 c1 = Lstr(L"版本", L"版本", L"Ver"),
                 c2 = Lstr(L"文件数", L"檔案數", L"Files"),
                 c3 = L"eboot",
                 c4 = Lstr(L"状态", L"狀態", L"Status");
    col.pszText = c0.data(); col.cx = S(290); ListView_InsertColumn(st.lv, 0, &col);
    col.pszText = c1.data(); col.cx = S(72);  ListView_InsertColumn(st.lv, 1, &col);
    col.pszText = c2.data(); col.cx = S(72);  ListView_InsertColumn(st.lv, 2, &col);
    col.pszText = c3.data(); col.cx = S(104); ListView_InsertColumn(st.lv, 3, &col);
    col.pszText = c4.data(); col.cx = S(210); ListView_InsertColumn(st.lv, 4, &col);

    st.lbl_sum = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                 S(16), S(352), W - S(32), S(24), st.hwnd, nullptr, hi, nullptr);
    set_font(st.lbl_sum, g_font_small);

    int by = H - S(42);
    st.btn_pkg     = CreateWindowExW(0, L"BUTTON", Lstr(L"导入 .pkg 补丁…", L"匯入 .pkg 補丁…", L"Import .pkg…"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(16),  by, S(132), S(28), st.hwnd, HMENU(ID_PATCH_IMPORT_PKG), hi, nullptr);
    st.btn_folder  = CreateWindowExW(0, L"BUTTON", Lstr(L"导入文件夹…", L"匯入資料夾…", L"Import Folder…"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(156), by, S(116), S(28), st.hwnd, HMENU(ID_PATCH_IMPORT_FOLDER), hi, nullptr);
    st.btn_remove  = CreateWindowExW(0, L"BUTTON", Lstr(L"移除选中", L"移除選取", L"Remove"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(280), by, S(90),  S(28), st.hwnd, HMENU(ID_PATCH_REMOVE), hi, nullptr);
    st.btn_open    = CreateWindowExW(0, L"BUTTON", Lstr(L"打开目录", L"開啟目錄", L"Open Folder"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(378), by, S(100), S(28), st.hwnd, HMENU(ID_PATCH_OPEN), hi, nullptr);
    st.btn_refresh = CreateWindowExW(0, L"BUTTON", Lstr(L"刷新", L"重新整理", L"Refresh"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     S(486), by, S(78),  S(28), st.hwnd, HMENU(ID_PATCH_REFRESH), hi, nullptr);
    st.btn_close   = CreateWindowExW(0, L"BUTTON", Lstr(L"完成", L"完成", L"Done"),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                     W - S(108), by, S(92), S(28), st.hwnd, HMENU(ID_PATCH_CLOSE), hi, nullptr);
    set_font(st.btn_pkg, g_font_ui); set_font(st.btn_folder, g_font_ui); set_font(st.btn_remove, g_font_ui);
    set_font(st.btn_open, g_font_ui); set_font(st.btn_refresh, g_font_ui); set_font(st.btn_close, g_font_ui);

    patch_dlg_refresh(&st);
    EnableWindow(parent, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(st.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(parent, TRUE);
    DestroyWindow(st.hwnd);
    SetForegroundWindow(parent);
    g_patch_state = nullptr;
}

// ---- Main Native Launcher Window (1:1 Mac Port ps4_settings.m) ----
enum CtrlId {
    ID_DIR_EDIT = 1001, ID_DIR_BROWSE,
    ID_PRESET, ID_WINMODE, ID_RES, ID_FPS, ID_ANISO, ID_GPU, ID_LANG,
    ID_CHK_FSR1, ID_CHK_RCAS, ID_CHK_VSYNC, ID_CHK_LOWMEM, ID_CHK_HUD, ID_CHK_VIB, ID_CHK_REMEMBER,
    ID_BTN_KEYBINDS, ID_BTN_PADMAP, ID_BTN_CHEATS, ID_BTN_DLC, ID_BTN_PATCHES,
    ID_BTN_RUNLOG, ID_BTN_AUDIOLOG, ID_BTN_CAPTURES, ID_BTN_SAVES, ID_BTN_APPDATA,
    ID_BTN_LAUNCH, ID_BTN_QUIT,
    ID_LBL_TITLE, ID_LBL_SUB, ID_LBL_STATUS,
    ID_LBL_DIR, ID_LBL_PRESET, ID_LBL_WINMODE, ID_LBL_RES, ID_LBL_FPS, ID_LBL_ANISO, ID_LBL_GPU, ID_LBL_LANG,
};

constexpr UINT WM_APP_STATUS = WM_APP + 1;
constexpr UINT WM_APP_LAUNCH_DONE = WM_APP + 2;

struct MainWin {
    HWND hwnd = nullptr;
    HWND header_bg = nullptr;
    HWND dir_edit = nullptr, dir_browse = nullptr;
    HWND preset = nullptr, winmode = nullptr, res = nullptr, fps = nullptr, aniso = nullptr, gpu = nullptr, lang = nullptr;
    HWND chk_fsr1 = nullptr, chk_rcas = nullptr, chk_vsync = nullptr, chk_lowmem = nullptr, chk_hud = nullptr, chk_vib = nullptr, chk_rem = nullptr;
    HWND btn_keybinds = nullptr, btn_padmap = nullptr, btn_cheats = nullptr, btn_dlc = nullptr, btn_patches = nullptr;
    HWND btn_runlog = nullptr, btn_audiolog = nullptr, btn_captures = nullptr, btn_saves = nullptr, btn_appdata = nullptr;
    HWND btn_launch = nullptr, btn_quit = nullptr;
    HWND lbl_title = nullptr, lbl_sub = nullptr, lbl_status = nullptr;
    HWND lbls[8] = {};
    int header_h = 0;
    int footer_y = 0;
    bool busy = false;
    bool syncing = false;
} g_main;

void populate_combo(HWND cb, const std::vector<std::wstring>& items, int sel) {
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (const auto& s : items) SendMessageW(cb, CB_ADDSTRING, 0, LPARAM(s.c_str()));
    SendMessageW(cb, CB_SETCURSEL, WPARAM(std::clamp(sel, 0, std::max(0, int(items.size()) - 1))), 0);
}

void sync_ui_texts_and_values() {
    g_main.syncing = true;
    SetWindowTextW(g_main.hwnd, Lstr(
        L"战国BASARA 真田幸村传 — 启动器",
        L"戰國BASARA 真田幸村傳 — 啟動器",
        L"Sengoku BASARA: Sanada Yukimura-den — Launcher"));
    SetWindowTextW(g_main.lbl_title, Lstr(
        L"战国BASARA 真田幸村传 — 启动器",
        L"戰國BASARA 真田幸村傳 — 啟動器",
        L"Sengoku BASARA: Sanada Yukimura-den — Launcher"));
    SetWindowTextW(g_main.lbl_sub, Lstr(
        L"选择游戏目录 (CUSA04918 / CUSA04243)、画质、作弊、DLC 与补丁后点击「启动游戏」。\n游戏内按 Insert 或 R3 + L2 打开设置菜单，按 F12 截图，F11 渲染捕获。",
        L"選擇遊戲目錄 (CUSA04918 / CUSA04243)、畫質、作弊、DLC 與補丁後點擊「啟動遊戲」。\n遊戲內按 Insert 或 R3 + L2 開啟設定選單，按 F12 截圖，F11 渲染擷取。",
        L"Select game folder (CUSA04918 / CUSA04243), graphics, cheats, DLC & patches, then click Launch.\nIn-game: Insert / R3+L2 Settings, F12 Screenshot, F11 Frame Capture."));

    const wchar_t* lzhs[8] = {L"游戏目录：", L"画质预设：", L"窗口模式：", L"分辨率：", L"帧率上限：", L"各向异性过滤：", L"图形处理器：", L"界面语言："};
    const wchar_t* lzht[8] = {L"遊戲目錄：", L"畫質預設：", L"視窗模式：", L"解析度：", L"幀率上限：", L"各向異性過濾：", L"圖形處理器：", L"介面語言："};
    const wchar_t* len[8]  = {L"Game Folder:", L"Graphics Preset:", L"Window Mode:", L"Resolution:", L"Frame Limit:", L"Anisotropic:", L"Graphics Card:", L"Language:"};
    for (int i = 0; i < 8; ++i) SetWindowTextW(g_main.lbls[i], Lstr(lzhs[i], lzht[i], len[i]));

    SetWindowTextW(g_main.dir_browse, Lstr(L"选择目录…", L"選擇目錄…", L"Browse…"));
    SetWindowTextW(g_main.dir_edit, g_cfg.game_dir.empty()
        ? Lstr(L"未选择 — 请点击右侧「选择目录…」", L"未選擇 — 請點擊右側「選擇目錄…」", L"Not set — click Browse…")
        : to_wide(g_cfg.game_dir).c_str());

    populate_combo(g_main.preset, {
        Lstr(L"低配流畅（8GB 内存 / 核显）", L"低配流暢（8GB 記憶體 / 內顯）", L"Low / Smooth (8GB RAM / iGPU)"),
        Lstr(L"均衡推荐（1080p 原生）", L"均衡推薦（1080p 原生）", L"Balanced (1080p Native — Recommended)"),
        Lstr(L"高配极致（2K / 120帧 高画质）", L"高配極致（2K / 120幀 高畫質）", L"High Quality (1440p / 120 FPS)"),
        Lstr(L"自定义", L"自訂", L"Custom"),
    }, g_cfg.preset);

    populate_combo(g_main.winmode, {
        Lstr(L"窗口化", L"視窗化", L"Windowed"),
        Lstr(L"无边框窗口化", L"無邊框視窗化", L"Borderless Windowed"),
        Lstr(L"全屏", L"全螢幕", L"Fullscreen"),
    }, g_cfg.window_mode);

    populate_combo(g_main.res, {
        Lstr(L"960 × 540 (540p — 超低配)", L"960 × 540 (540p — 超低配)", L"960 × 540 (540p — Ultra Low)"),
        Lstr(L"1280 × 720 (720p — 低配流畅)", L"1280 × 720 (720p — 低配流暢)", L"1280 × 720 (720p — Smooth)"),
        Lstr(L"1600 × 900 (900p — 省电)", L"1600 × 900 (900p — 省電)", L"1600 × 900 (900p)"),
        Lstr(L"1920 × 1080 (1080p — 原生)", L"1920 × 1080 (1080p — 原生)", L"1920 × 1080 (1080p — Native)"),
        Lstr(L"2560 × 1440 (2K QHD — 高清)", L"2560 × 1440 (2K QHD — 高清)", L"2560 × 1440 (2K QHD)"),
        Lstr(L"3840 × 2160 (4K UHD — 超清)", L"3840 × 2160 (4K UHD — 超清)", L"3840 × 2160 (4K UHD)"),
    }, g_cfg.resolution);

    int fps_sel = 0;
    for (int i = 0; i < 7; ++i) if (kFpsValues[i] == g_cfg.fps_limit) fps_sel = i;
    populate_combo(g_main.fps, {
        Lstr(L"60 FPS（游戏原始·推荐）", L"60 FPS（遊戲原始·推薦）", L"60 FPS (Game Default)"),
        L"90 FPS", L"120 FPS", L"144 FPS", L"165 FPS", L"240 FPS",
        Lstr(L"无限制 (Unlimited)", L"無限制 (Unlimited)", L"Unlimited"),
    }, fps_sel);

    int aniso_sel = 0;
    for (int i = 0; i < 5; ++i) if (kAnisoValues[i] == g_cfg.aniso) aniso_sel = i;
    populate_combo(g_main.aniso, {
        Lstr(L"游戏默认", L"遊戲預設", L"Game Default"),
        Lstr(L"2×（低配省电）", L"2×（低配省電）", L"2× (Performance)"),
        L"4×",
        Lstr(L"8×（均衡推荐）", L"8×（均衡推薦）", L"8× (Balanced)"),
        Lstr(L"16×（高画质最清晰）", L"16×（高畫質最清晰）", L"16× (Sharpest)"),
    }, aniso_sel);

    std::vector<std::wstring> gpu_items;
    gpu_items.push_back(Lstr(L"自动（优先独立显卡）", L"自動（優先獨立顯示卡）", L"Auto (Prefer Discrete GPU)"));
    int gpu_sel = 0;
    for (size_t i = 0; i < g_vk.gpus.size(); ++i) {
        const auto& g = g_vk.gpus[i];
        std::wstring tag = (g.type == 2) ? L"dGPU" : (g.type == 1 ? L"iGPU" : L"GPU");
        std::wstring item = L"GPU " + std::to_wstring(g.index) + L": " + to_wide(g.name) +
                            L" (" + tag + L", Vulkan " + std::to_wstring(g.major) + L"." + std::to_wstring(g.minor) + L")";
        gpu_items.push_back(item);
        if (g.index == g_cfg.gpu_index) gpu_sel = int(i + 1);
    }
    populate_combo(g_main.gpu, gpu_items, gpu_sel);

    populate_combo(g_main.lang, {L"简体中文", L"繁體中文", L"English"}, g_cfg.lang);

    SetWindowTextW(g_main.chk_fsr1, Lstr(L"FSR 1 超分辨率", L"FSR 1 超解析度", L"FSR 1 Upscaling"));
    SetWindowTextW(g_main.chk_rcas, Lstr(L"RCAS 锐化增强", L"RCAS 銳化增強", L"RCAS Sharpening"));
    SetWindowTextW(g_main.chk_vsync, Lstr(L"垂直同步 (VSync)", L"垂直同步 (VSync)", L"VSync"));
    SetWindowTextW(g_main.chk_lowmem, Lstr(L"低内存优化 (8GB 推荐)", L"低記憶體最佳化 (8GB 推薦)", L"Low-Memory Mode (8GB)"));
    SetWindowTextW(g_main.chk_hud, Lstr(L"显示左上角性能面板 (FPS)", L"顯示左上角效能面板 (FPS)", L"Show Top-Left FPS HUD"));
    SetWindowTextW(g_main.chk_vib, Lstr(L"手柄震动", L"手把震動", L"Controller Vibration"));
    SetWindowTextW(g_main.chk_rem, Lstr(L"记住这些设置", L"記住這些設定", L"Remember these settings"));

    SendMessageW(g_main.chk_fsr1, BM_SETCHECK, g_cfg.fsr1 ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_rcas, BM_SETCHECK, g_cfg.rcas ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_vsync, BM_SETCHECK, g_cfg.vsync ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_lowmem, BM_SETCHECK, g_cfg.low_mem ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_hud, BM_SETCHECK, g_cfg.hud ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_vib, BM_SETCHECK, g_cfg.vibration ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_main.chk_rem, BM_SETCHECK, g_cfg.remember ? BST_CHECKED : BST_UNCHECKED, 0);

    SetWindowTextW(g_main.btn_keybinds, Lstr(L"按键映射…", L"按鍵映射…", L"Key Bindings…"));
    SetWindowTextW(g_main.btn_padmap, Lstr(L"手柄映射…", L"手把映射…", L"Gamepad…"));
    SetWindowTextW(g_main.btn_cheats, Lstr(L"作弊选项…", L"作弊選項…", L"Cheats…"));
    SetWindowTextW(g_main.btn_dlc, Lstr(L"DLC 管理…", L"DLC 管理…", L"Manage DLC…"));
    SetWindowTextW(g_main.btn_patches, Lstr(L"补丁/更新…", L"補丁/更新…", L"Patches…"));
    SetWindowTextW(g_main.btn_runlog, Lstr(L"运行日志", L"執行日誌", L"Run Log"));
    SetWindowTextW(g_main.btn_audiolog, Lstr(L"音频日志", L"音訊日誌", L"Audio Log"));
    SetWindowTextW(g_main.btn_captures, Lstr(L"截图与捕获", L"截圖與擷取", L"Captures"));
    SetWindowTextW(g_main.btn_saves, Lstr(L"存档目录", L"存檔目錄", L"Saves"));
    SetWindowTextW(g_main.btn_appdata, Lstr(L"应用数据目录", L"應用資料目錄", L"App Data"));
    SetWindowTextW(g_main.btn_launch, Lstr(L"启动游戏", L"啟動遊戲", L"Launch Game"));
    SetWindowTextW(g_main.btn_quit, Lstr(L"退出", L"離開", L"Quit"));
    if (!g_main.busy) {
        SetWindowTextW(g_main.lbl_status, ready_status_text().c_str());
    }
    g_main.syncing = false;
}

void read_ui_into_cfg() {
    g_cfg.preset = int(SendMessageW(g_main.preset, CB_GETCURSEL, 0, 0));
    g_cfg.window_mode = std::clamp(int(SendMessageW(g_main.winmode, CB_GETCURSEL, 0, 0)), 0, 2);
    g_cfg.resolution = std::clamp(int(SendMessageW(g_main.res, CB_GETCURSEL, 0, 0)), 0, 5);
    int fi = std::clamp(int(SendMessageW(g_main.fps, CB_GETCURSEL, 0, 0)), 0, 6);
    g_cfg.fps_limit = kFpsValues[fi];
    int ai = std::clamp(int(SendMessageW(g_main.aniso, CB_GETCURSEL, 0, 0)), 0, 4);
    g_cfg.aniso = kAnisoValues[ai];
    int gi = int(SendMessageW(g_main.gpu, CB_GETCURSEL, 0, 0));
    g_cfg.gpu_index = (gi > 0 && size_t(gi - 1) < g_vk.gpus.size()) ? g_vk.gpus[gi - 1].index : -1;
    g_cfg.lang = std::clamp(int(SendMessageW(g_main.lang, CB_GETCURSEL, 0, 0)), 0, 2);
    g_cfg.fsr1 = (SendMessageW(g_main.chk_fsr1, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.rcas = (SendMessageW(g_main.chk_rcas, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.vsync = (SendMessageW(g_main.chk_vsync, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.low_mem = (SendMessageW(g_main.chk_lowmem, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.hud = (SendMessageW(g_main.chk_hud, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.vibration = (SendMessageW(g_main.chk_vib, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_cfg.remember = (SendMessageW(g_main.chk_rem, BM_GETCHECK, 0, 0) == BST_CHECKED);
}

void set_controls_enabled(bool en) {
    HWND ctrls[] = {
        g_main.dir_browse, g_main.preset, g_main.winmode, g_main.res, g_main.fps,
        g_main.aniso, g_main.gpu, g_main.lang, g_main.chk_fsr1, g_main.chk_rcas,
        g_main.chk_vsync, g_main.chk_lowmem, g_main.chk_hud, g_main.chk_vib,
        g_main.chk_rem, g_main.btn_keybinds, g_main.btn_padmap, g_main.btn_cheats, g_main.btn_dlc, g_main.btn_patches, g_main.btn_launch
    };
    for (HWND h : ctrls) if (h) EnableWindow(h, en ? TRUE : FALSE);
}

struct LaunchOutcome {
    bool ok = false;
    DWORD exit_code = 0;
    std::wstring error_msg;
};

void post_status(const std::wstring& s) {
    auto* copy = new std::wstring(s);
    PostMessageW(g_main.hwnd, WM_APP_STATUS, 0, LPARAM(copy));
}

void launch_worker_thread() {
    auto* out = new LaunchOutcome();
    std::string err;
    fs::path game_path(to_wide(g_cfg.game_dir));
    fs::path core_exe = g_bin_dir / "yukimura-core.exe";

    if (!fs::is_regular_file(core_exe)) {
        out->error_msg = Lstr(L"找不到核心运行时 bin\\yukimura-core.exe，请重新解压完整包。",
                              L"找不到核心執行檔 bin\\yukimura-core.exe，請重新解壓縮完整封包。",
                              L"Core runtime bin\\yukimura-core.exe is missing.");
        PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
        return;
    }

    std::string tid = active_title_id();
    fs::path dlc_dir = get_dlc_dir_for_tid(tid);
    std::error_code ec;
    fs::create_directories(dlc_dir, ec);
    fs::create_directories(g_user_dir, ec);
    fs::create_directories(g_user_dir / "screenshots", ec);

    // Collect enabled DLC entitlement labels for this Title ID
    std::vector<std::string> enabled_dlc;
    const auto& dis_dlc = g_cfg.dlc_disabled_by_tid[tid];
    for (const auto& d : yukimura::scan_dlc_dir(dlc_dir, tid)) {
        if (d.valid && !dis_dlc.count(d.label)) enabled_dlc.push_back(d.label);
    }

    // Collect enabled patches for this Title ID and build non-destructive app0 overlay if any are enabled
    fs::path effective_app0 = game_path;
    std::vector<fs::path> enabled_patches = collect_enabled_patch_dirs(tid);
    if (!enabled_patches.empty()) {
        post_status(Lstr(L"正在挂载补丁覆盖层…", L"正在掛載補丁覆蓋層…", L"Mounting patch overlay…"));
        fs::path merged_dir = g_out_dir / "merged_app0" / tid;
        ps4patch::OverlayStats ov_stats;
        if (!ps4patch::build_merged_overlay(game_path, enabled_patches, merged_dir, ov_stats, err)) {
            out->error_msg = to_wide("构建补丁覆盖层失败 / Failed to build patch overlay:\n" + err);
            PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
            return;
        }
        effective_app0 = merged_dir;
    }

    if (!yukimura::prepare_game_image(effective_app0, g_out_dir, [](const std::string& msg) {
            post_status(to_wide(msg));
        }, err, enabled_dlc)) {
        out->error_msg = to_wide("准备游戏映像失败 / Failed to prepare image:\n" + err);
        PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
        return;
    }

    // Collect enabled built-in cheats + user GoldHEN JSON mods for this Title ID
    uint32_t cheat_flags = g_cfg.cheat_flags_by_tid[tid] & 0x7u;
    std::vector<yukimura::GoldHenMod> enabled_mods;
    const auto& on_mods = g_cfg.goldhen_enabled_by_tid[tid];
    if (!on_mods.empty()) {
        for (const auto& m : yukimura::scan_goldhen_cheats(get_cheats_dir_for_tid(tid), tid)) {
            if (on_mods.count(m.uid)) enabled_mods.push_back(m);
        }
    }

    std::string res_key = kResKeys[std::clamp(g_cfg.resolution, 0, 5)];
    bool want_unlimited = (g_cfg.fps_limit != 60);
    bool want_patches = want_unlimited || (res_key != "native") || (cheat_flags != 0) || !enabled_mods.empty();
    int patch_writes = 0;
    bool fps_applied = false;
    fs::path patches_path = g_out_dir / "patches.bin";
    if (want_patches) {
        post_status(Lstr(L"正在生成帧率/分辨率/作弊补丁…", L"正在產生幀率/解析度/作弊補丁…", L"Generating FPS / resolution / cheat patches…"));
        if (!yukimura::build_patches(g_out_dir / "eboot.elf", patches_path, want_unlimited, res_key,
                                     patch_writes, fps_applied, err, cheat_flags, enabled_mods)) {
            out->error_msg = to_wide("生成补丁失败 / Failed to build patches:\n" + err);
            PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
            return;
        }
    }

    // Build environment variables for yukimura-core.exe
    DWORD old_path_len = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::wstring new_path = g_bin_dir.wstring();
    if (old_path_len > 1) {
        std::wstring old_path(old_path_len, L'\0');
        GetEnvironmentVariableW(L"PATH", old_path.data(), old_path_len);
        old_path.resize(wcslen(old_path.c_str()));
        new_path += L";" + old_path;
    }
    SetEnvironmentVariableW(L"PATH", new_path.c_str());
    SetEnvironmentVariableW(L"SPARTAN_GPU_USER_DIR", g_user_dir.wstring().c_str());
    SetEnvironmentVariableW(L"SPARTAN_CONFIG", (g_user_dir / "yukimura.ini").wstring().c_str());
    // Pass numeric PS4 SCE_SYSTEM_PARAM_LANG_* code: 0 = Japanese (CUSA04243), 10 = Traditional Chinese (CUSA04918)
    bool is_jp_build = (g_detected_title_id == "CUSA04243");
    SetEnvironmentVariableW(L"SPARTAN_LANGUAGE", is_jp_build ? L"0" : L"10");
    SetEnvironmentVariableW(L"SPARTAN_SHOW_FPS", g_cfg.hud ? L"1" : L"0");
    SetEnvironmentVariableW(L"SPARTAN_WINDOW_TITLE", L"Sengoku Basara Sanada Yukimura-den Win");
    SetEnvironmentVariableW(L"DISABLE_LAYER_AMD_SWITCHABLE_GRAPHICS_1", L"1");
    SetEnvironmentVariableW(L"SPARTAN_UPSCALER", L"off");
    SetEnvironmentVariableW(L"SPARTAN_OBJECT_MOTION", L"0");

    // Pick GPU ID (auto prefers discrete GPU)
    int chosen_gpu = g_cfg.gpu_index;
    if (chosen_gpu < 0) {
        for (const auto& g : g_vk.gpus) {
            if (g.type == 2) { chosen_gpu = g.index; break; }
        }
    }
    if (chosen_gpu >= 0) {
        SetEnvironmentVariableW(L"SPARTAN_GPU_ID", std::to_wstring(chosen_gpu).c_str());
    } else {
        SetEnvironmentVariableW(L"SPARTAN_GPU_ID", nullptr);
    }

    // Memory budget matching basara4-native-pc + 8GB low-memory preset
    if (g_cfg.low_mem) {
        SetEnvironmentVariableW(L"SPARTAN_DMEM_MB", L"2560");
    } else if (res_key == "1440p" || res_key == "4K") {
        SetEnvironmentVariableW(L"SPARTAN_DMEM_MB", L"4800");
    } else {
        SetEnvironmentVariableW(L"SPARTAN_DMEM_MB", nullptr);
    }

    if (want_unlimited && fps_applied) {
        SetEnvironmentVariableW(L"SPARTAN_VBLANK_HZ", L"0");
        SetEnvironmentVariableW(L"SPARTAN_FPS_LIMIT", std::to_wstring(g_cfg.fps_limit).c_str());
    } else {
        SetEnvironmentVariableW(L"SPARTAN_VBLANK_HZ", nullptr);
        SetEnvironmentVariableW(L"SPARTAN_FPS_LIMIT", L"60");
    }

    // Sub-1080p internal render resolution hint
    auto [rw, rh] = yukimura::resolution_render_size(res_key);
    if (rw < 1920 && rh < 1080) {
        SetEnvironmentVariableW(L"SPARTAN_RENDER_RES", to_wide(std::to_string(rw) + "x" + std::to_string(rh)).c_str());
    } else {
        SetEnvironmentVariableW(L"SPARTAN_RENDER_RES", nullptr);
    }

    // Keybinds -> SPARTAN_KEY_MAP
    std::string kmap;
    for (int i = 0; i < kKeybindCount; ++i) {
        if (i > 0) kmap += ",";
        kmap += std::string(kKeybinds[i].id) + "=" + (g_cfg.keys[i].empty() ? "None" : g_cfg.keys[i]);
    }
    SetEnvironmentVariableW(L"SPARTAN_KEY_MAP", to_wide(kmap).c_str());

    // Optional saved gamepad mapping file
    fs::path pad_map_file = g_user_dir / "gamepad_mapping.txt";
    if (fs::is_regular_file(pad_map_file)) {
        SetEnvironmentVariableW(L"SDL_GAMECONTROLLERCONFIG_FILE", pad_map_file.wstring().c_str());
    }

    // Audio diagnostic log (user\audio_debug.log, rotating previous)
    fs::path audio_log = g_user_dir / "audio_debug.log";
    if (fs::is_regular_file(audio_log, ec)) {
        fs::rename(audio_log, g_user_dir / "audio_debug.previous.log", ec);
    }
    SetEnvironmentVariableW(L"SPARTAN_AUDIO_DEBUG", audio_log.wstring().c_str());

    // Build command line matching probe.c exact CLI flags:
    // yukimura-core.exe out\boot-linked.bin --content-profile out\content.bin --app0 <game> --user <user> --dlc-dir <dlc_dir> [--patches out\patches.bin]
    std::wstring cmd = L"\"" + core_exe.wstring() + L"\" \"" + (g_out_dir / "boot-linked.bin").wstring() +
                       L"\" --content-profile \"" + (g_out_dir / "content.bin").wstring() +
                       L"\" --app0 \"" + effective_app0.wstring() +
                       L"\" --user \"" + g_user_dir.wstring() +
                       L"\" --dlc-dir \"" + dlc_dir.wstring() + L"\"";
    if (want_patches && patch_writes > 0) {
        cmd += L" --patches \"" + patches_path.wstring() + L"\"";
    }

    // Rotate and redirect stdout/stderr to user\run.log
    fs::path run_log = g_user_dir / "run.log";
    if (fs::is_regular_file(run_log, ec)) {
        fs::rename(run_log, g_user_dir / "run.previous.log", ec);
    }
    SECURITY_ATTRIBUTES sa{}; sa.nLength = sizeof(sa); sa.bInheritHandle = TRUE;
    HANDLE log_h = CreateFileW(run_log.wstring().c_str(),
                               GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW si{}; si.cb = sizeof(si);
    if (log_h != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = log_h;
        si.hStdError = log_h;
        si.hStdInput = INVALID_HANDLE_VALUE;
    }
    PROCESS_INFORMATION pi{};
    post_status(Lstr(L"游戏运行中…", L"遊戲執行中…", L"Game running…"));
    if (!CreateProcessW(core_exe.wstring().c_str(), cmd.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW, nullptr, g_root_dir.wstring().c_str(), &si, &pi)) {
        DWORD e = GetLastError();
        if (log_h != INVALID_HANDLE_VALUE) CloseHandle(log_h);
        out->error_msg = Lstr(L"无法启动 yukimura-core.exe（错误代码 ",
                              L"無法啟動 yukimura-core.exe（錯誤代碼 ",
                              L"Failed to start yukimura-core.exe (Error ") +
                         std::to_wstring(e) + L")";
        PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
        return;
    }

    ShowWindow(g_main.hwnd, SW_HIDE);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (log_h != INVALID_HANDLE_VALUE) CloseHandle(log_h);

    out->ok = (code == 0);
    out->exit_code = code;
    PostMessageW(g_main.hwnd, WM_APP_LAUNCH_DONE, 0, LPARAM(out));
}

LRESULT CALLBACK main_win_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT cr{}; GetClientRect(hwnd, &cr);
        // White top header card (Mac NSAlert / modern Windows task dialog look)
        RECT hdr{0, 0, cr.right, g_main.header_h};
        FillRect(hdc, &hdr, g_br_white);
        // Subtle 1px divider under header
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(220, 220, 224));
        HGDIOBJ old = SelectObject(hdc, pen);
        MoveToEx(hdc, 0, g_main.header_h, nullptr);
        LineTo(hdc, cr.right, g_main.header_h);
        // Subtle 1px divider above footer
        MoveToEx(hdc, 0, g_main.footer_y, nullptr);
        LineTo(hdc, cr.right, g_main.footer_y);
        SelectObject(hdc, old);
        DeleteObject(pen);
        // Draw crisp 56x56 app icon in header
        if (g_app_icon_big) {
            DrawIconEx(hdc, S(20), S(16), g_app_icon_big, S(56), S(56), 0, nullptr, DI_NORMAL);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        HWND ctrl = reinterpret_cast<HWND>(lp);
        if (ctrl == g_main.lbl_title || ctrl == g_main.lbl_sub) {
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            SetTextColor(hdc, (ctrl == g_main.lbl_sub) ? RGB(95, 95, 102) : GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(g_br_white);
        }
        SetBkColor(hdc, GetSysColor(COLOR_BTNFACE));
        SetTextColor(hdc, (ctrl == g_main.lbl_status) ? RGB(95, 95, 102) : GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(g_br_face);
    }
    case WM_APP_STATUS: {
        auto* s = reinterpret_cast<std::wstring*>(lp);
        if (s) {
            SetWindowTextW(g_main.lbl_status, s->c_str());
            delete s;
        }
        return 0;
    }
    case WM_APP_LAUNCH_DONE: {
        auto* out = reinterpret_cast<LaunchOutcome*>(lp);
        g_main.busy = false;
        set_controls_enabled(true);
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        if (out) {
            if (!out->error_msg.empty()) {
                MessageBoxW(hwnd, out->error_msg.c_str(), Lstr(L"启动失败", L"啟動失敗", L"Launch Failed"), MB_ICONERROR | MB_OK);
            } else if (!out->ok) {
                wchar_t buf[512];
                _snwprintf(buf, 512,
                    Lstr(L"游戏异常退出（退出码 0x%08lX）。\n\n常见原因：\n• 显卡驱动未更新至支持 Vulkan 1.3 的最新版本\n• 8GB 内存电脑未开启 Windows 虚拟内存或画质预设过高\n\n是否立即打开运行日志 (user\\run.log)？",
                         L"遊戲異常結束（結束碼 0x%08lX）。\n\n常見原因：\n• 顯示卡驅動未更新至支援 Vulkan 1.3 的最新版本\n• 8GB 記憶體電腦未開啟 Windows 虛擬記憶體或畫質預設過高\n\n是否立即開啟執行日誌 (user\\run.log)？",
                         L"Game exited with error code 0x%08lX.\n\nCommon causes:\n• GPU driver does not support Vulkan 1.3 yet\n• Low RAM / Windows paging file disabled\n\nOpen user\\run.log now?"),
                    out->exit_code);
                if (MessageBoxW(hwnd, buf, Lstr(L"游戏已退出", L"遊戲已結束", L"Game Exited"), MB_ICONWARNING | MB_YESNO) == IDYES) {
                    ShellExecuteW(hwnd, L"open", (g_user_dir / "run.log").wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            } else {
                // Reload any changes user made in the in-game ImGui menu
                load_all_settings();
                sync_ui_texts_and_values();
            }
            delete out;
        }
        SetWindowTextW(g_main.lbl_status, ready_status_text().c_str());
        return 0;
    }
    case WM_COMMAND: {
        if (g_main.syncing || g_main.busy) return 0;
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        if (id == ID_DIR_BROWSE && code == BN_CLICKED) {
            std::wstring chosen = pick_folder_dialog(hwnd, to_wide(g_cfg.game_dir));
            if (!chosen.empty()) {
                if (!yukimura::is_valid_game_dir(fs::path(chosen))) {
                    MessageBoxW(hwnd,
                        Lstr(L"所选目录中未找到 eboot.bin、sce_sys\\param.sfo 或 sce_module\\libc.prx。\n请选择正确的 PS4 解包游戏目录（CUSA04918 / CUSA04243）。",
                             L"所選目錄中未找到 eboot.bin、sce_sys\\param.sfo 或 sce_module\\libc.prx。\n請選擇正確的 PS4 解包遊戲目錄（CUSA04918 / CUSA04243）。",
                             L"Selected folder does not contain eboot.bin, sce_sys\\param.sfo and sce_module\\libc.prx.\nPlease select a valid extracted PS4 CUSA04918 / CUSA04243 folder."),
                        Lstr(L"游戏目录无效", L"遊戲目錄無效", L"Invalid Game Folder"), MB_ICONWARNING | MB_OK);
                } else {
                    g_cfg.game_dir = to_utf8(chosen);
                    refresh_detected_title_id();
                    SetWindowTextW(g_main.dir_edit, chosen.c_str());
                    SetWindowTextW(g_main.lbl_status, ready_status_text().c_str());
                    save_settings_and_ini();
                }
            }
            return 0;
        }
        if (id == ID_PRESET && code == CBN_SELCHANGE) {
            int p = int(SendMessageW(g_main.preset, CB_GETCURSEL, 0, 0));
            if (p >= 0 && p <= 2) {
                apply_preset(g_cfg, p);
                sync_ui_texts_and_values();
            }
            return 0;
        }
        if (id == ID_LANG && code == CBN_SELCHANGE) {
            read_ui_into_cfg();
            sync_ui_texts_and_values();
            return 0;
        }
        if ((id == ID_RES || id == ID_FPS || id == ID_ANISO) && code == CBN_SELCHANGE) {
            read_ui_into_cfg();
            g_cfg.preset = 3; // Custom
            SendMessageW(g_main.preset, CB_SETCURSEL, 3, 0);
            return 0;
        }
        if ((id == ID_CHK_FSR1 || id == ID_CHK_RCAS || id == ID_CHK_VSYNC || id == ID_CHK_LOWMEM) && code == BN_CLICKED) {
            read_ui_into_cfg();
            g_cfg.preset = 3; // Custom
            SendMessageW(g_main.preset, CB_SETCURSEL, 3, 0);
            return 0;
        }
        if (id == ID_BTN_KEYBINDS && code == BN_CLICKED) {
            show_keybind_editor(hwnd);
            return 0;
        }
        if (id == ID_BTN_PADMAP && code == BN_CLICKED) {
            fs::path mapper = g_bin_dir / "yukimura-pad-mapper.exe";
            if (!fs::is_regular_file(mapper)) {
                MessageBoxW(hwnd, Lstr(L"未找到 bin\\yukimura-pad-mapper.exe。", L"未找到 bin\\yukimura-pad-mapper.exe。", L"bin\\yukimura-pad-mapper.exe not found."),
                            Lstr(L"手柄映射", L"手把映射", L"Gamepad Mapper"), MB_ICONERROR | MB_OK);
                return 0;
            }
            std::error_code ec;
            fs::create_directories(g_user_dir, ec);
            std::wstring args = L"\"" + (g_user_dir / "gamepad_mapping.txt").wstring() + L"\"";
            ShellExecuteW(hwnd, L"open", mapper.wstring().c_str(), args.c_str(), g_bin_dir.wstring().c_str(), SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_BTN_CHEATS && code == BN_CLICKED) {
            show_cheats_dialog(hwnd);
            return 0;
        }
        if (id == ID_BTN_DLC && code == BN_CLICKED) {
            show_dlc_dialog(hwnd);
            return 0;
        }
        if (id == ID_BTN_PATCHES && code == BN_CLICKED) {
            show_patches_dialog(hwnd);
            SetWindowTextW(g_main.lbl_status, ready_status_text().c_str());
            return 0;
        }
        if (id == ID_BTN_RUNLOG && code == BN_CLICKED) {
            std::error_code ec;
            fs::create_directories(g_user_dir, ec);
            fs::path p = g_user_dir / "run.log";
            if (!fs::is_regular_file(p, ec)) p = g_user_dir;
            ShellExecuteW(hwnd, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_BTN_AUDIOLOG && code == BN_CLICKED) {
            std::error_code ec;
            fs::create_directories(g_user_dir, ec);
            fs::path p = g_user_dir / "audio_debug.log";
            if (!fs::is_regular_file(p, ec)) p = g_user_dir;
            ShellExecuteW(hwnd, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_BTN_CAPTURES && code == BN_CLICKED) {
            std::error_code ec;
            fs::path p = g_user_dir / "screenshots";
            fs::create_directories(p, ec);
            ShellExecuteW(hwnd, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_BTN_SAVES && code == BN_CLICKED) {
            std::error_code ec;
            fs::path p = g_user_dir / "savedata" / active_title_id();
            if (!fs::is_directory(p, ec)) {
                p = g_user_dir / "savedata";
                fs::create_directories(p, ec);
            }
            ShellExecuteW(hwnd, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == ID_BTN_APPDATA && code == BN_CLICKED) {
            std::error_code ec;
            fs::create_directories(g_user_dir, ec);
            ShellExecuteW(hwnd, L"open", g_user_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if ((id == ID_BTN_LAUNCH || id == IDOK) && code == BN_CLICKED) {
            read_ui_into_cfg();
            if (g_cfg.game_dir.empty() || !yukimura::is_valid_game_dir(fs::path(to_wide(g_cfg.game_dir)))) {
                MessageBoxW(hwnd,
                    Lstr(L"请先点击「选择目录…」选择您的 PS4《战国BASARA 真田幸村传》(CUSA04918 / CUSA04243) 解包游戏目录。",
                         L"請先點擊「選擇目錄…」選擇您的 PS4《戰國BASARA 真田幸村傳》(CUSA04918 / CUSA04243) 解包遊戲目錄。",
                         L"Please click Browse… to select your extracted PS4 CUSA04918 / CUSA04243 game folder first."),
                    Lstr(L"请先选择 PS4 游戏目录", L"請先選擇 PS4 遊戲目錄", L"Select Game Folder"), MB_ICONWARNING | MB_OK);
                return 0;
            }
            // Warn if Vulkan 1.3 is missing
            bool has_vk13 = g_vk.loaded && (g_vk.loader_major > 1 || (g_vk.loader_major == 1 && g_vk.loader_minor >= 3));
            bool gpu_vk13 = false;
            for (const auto& g : g_vk.gpus) {
                if (g.major > 1 || (g.major == 1 && g.minor >= 3)) gpu_vk13 = true;
            }
            if (!has_vk13 || !gpu_vk13) {
                int ans = MessageBoxW(hwnd,
                    Lstr(L"检测到本机尚未安装支持 Vulkan 1.3 的显卡驱动。\n请前往 NVIDIA / AMD / Intel 官网更新最新显卡驱动后再运行。\n\n是否仍要尝试启动？",
                         L"偵測到本機尚未安裝支援 Vulkan 1.3 的顯示卡驅動。\n請前往 NVIDIA / AMD / Intel 官網更新最新顯示卡驅動後再執行。\n\n是否仍要嘗試啟動？",
                         L"No Vulkan 1.3 GPU/driver was detected on this PC.\nPlease update your NVIDIA / AMD / Intel graphics driver.\n\nTry launching anyway?"),
                    Lstr(L"Vulkan 1.3 检查提醒", L"Vulkan 1.3 檢查提醒", L"Vulkan 1.3 Warning"), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
                if (ans != IDYES) return 0;
            }
            save_settings_and_ini();
            g_main.busy = true;
            set_controls_enabled(false);
            SetWindowTextW(g_main.lbl_status, Lstr(L"正在准备启动…", L"正在準備啟動…", L"Preparing to launch…"));
            std::thread(launch_worker_thread).detach();
            return 0;
        }
        if ((id == ID_BTN_QUIT || id == IDCANCEL) && code == BN_CLICKED) {
            read_ui_into_cfg();
            save_settings_and_ini();
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (!g_main.busy) {
            read_ui_into_cfg();
            save_settings_and_ini();
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShowCmd) {
    (void)hPrev; (void)lpCmdLine;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    wchar_t exe_buf[32768];
    GetModuleFileNameW(nullptr, exe_buf, 32768);
    g_root_dir = fs::path(exe_buf).parent_path();
    g_bin_dir = g_root_dir / "bin";
    g_user_dir = g_root_dir / "user";
    g_out_dir = g_root_dir / "out";
    SetCurrentDirectoryW(g_root_dir.wstring().c_str());

    g_vk = probe_vulkan();
    load_all_settings();

    HDC sdc = GetDC(nullptr);
    UINT dpi = sdc ? UINT(GetDeviceCaps(sdc, LOGPIXELSX)) : 96;
    if (sdc) ReleaseDC(nullptr, sdc);
    create_fonts_for_dpi(dpi);

    g_br_white = GetSysColorBrush(COLOR_WINDOW);
    g_br_face = GetSysColorBrush(COLOR_BTNFACE);
    g_app_icon_big = reinterpret_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(64), S(64), LR_DEFAULTCOLOR));
    g_app_icon_small = reinterpret_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(16), S(16), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = main_win_proc; wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = L"YukimuraNativeLauncher";
    wc.hIcon = g_app_icon_big; wc.hIconSm = g_app_icon_small;
    RegisterClassExW(&wc);

    const int W = S(580);
    g_main.header_h = S(92);
    const int row_y0 = g_main.header_h + S(16);
    const int row_step = S(34);
    const int chk_y0 = row_y0 + 8 * row_step + S(6);
    const int rem_y = chk_y0 + 3 * S(26) + S(2);
    const int btn_row1_y = rem_y + S(28);
    const int btn_row2_y = btn_row1_y + S(36);
    g_main.footer_y = btn_row2_y + S(40);
    const int H = g_main.footer_y + S(56);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{0, 0, W, H};
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int win_w = rc.right - rc.left, win_h = rc.bottom - rc.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    g_main.hwnd = CreateWindowExW(0, L"YukimuraNativeLauncher", L"戰國BASARA 真田幸村傳 — 启动器",
                                  style, sx, sy, win_w, win_h, nullptr, nullptr, hInst, nullptr);

    // Header Title + Subtitle
    g_main.lbl_title = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                       S(92), S(16), W - S(112), S(28), g_main.hwnd, HMENU(ID_LBL_TITLE), hInst, nullptr);
    set_font(g_main.lbl_title, g_font_title);
    g_main.lbl_sub = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                     S(92), S(46), W - S(112), S(38), g_main.hwnd, HMENU(ID_LBL_SUB), hInst, nullptr);
    set_font(g_main.lbl_sub, g_font_small);

    // 8 Aligned Form Rows (matching Mac Port ps4_settings.m)
    const int lx = S(18), lw = S(116), cx = S(142), cw = W - S(162);
    auto make_lbl = [&](int idx, int y) {
        g_main.lbls[idx] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE,
                                           lx, y, lw, S(24), g_main.hwnd, HMENU(INT_PTR(ID_LBL_DIR + idx)), hInst, nullptr);
        set_font(g_main.lbls[idx], g_font_ui);
    };
    auto make_combo = [&](int id, int y) -> HWND {
        HWND h = CreateWindowExW(0, L"COMBOBOX", L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                 cx, y, cw, S(240), g_main.hwnd, HMENU(INT_PTR(id)), hInst, nullptr);
        set_font(h, g_font_ui);
        return h;
    };

    // Row 0: Game Folder + Browse
    make_lbl(0, row_y0);
    g_main.dir_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
                                      cx, row_y0, cw - S(104), S(24), g_main.hwnd, HMENU(ID_DIR_EDIT), hInst, nullptr);
    set_font(g_main.dir_edit, g_font_ui);
    g_main.dir_browse = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                        cx + cw - S(96), row_y0 - S(1), S(96), S(26), g_main.hwnd, HMENU(ID_DIR_BROWSE), hInst, nullptr);
    set_font(g_main.dir_browse, g_font_ui);

    // Rows 1..7: Dropdowns
    make_lbl(1, row_y0 + 1 * row_step); g_main.preset  = make_combo(ID_PRESET,  row_y0 + 1 * row_step);
    make_lbl(2, row_y0 + 2 * row_step); g_main.winmode = make_combo(ID_WINMODE, row_y0 + 2 * row_step);
    make_lbl(3, row_y0 + 3 * row_step); g_main.res     = make_combo(ID_RES,     row_y0 + 3 * row_step);
    make_lbl(4, row_y0 + 4 * row_step); g_main.fps     = make_combo(ID_FPS,     row_y0 + 4 * row_step);
    make_lbl(5, row_y0 + 5 * row_step); g_main.aniso   = make_combo(ID_ANISO,   row_y0 + 5 * row_step);
    make_lbl(6, row_y0 + 6 * row_step); g_main.gpu     = make_combo(ID_GPU,     row_y0 + 6 * row_step);
    make_lbl(7, row_y0 + 7 * row_step); g_main.lang    = make_combo(ID_LANG,    row_y0 + 7 * row_step);

    // 2 Clean Columns of Native Checkboxes (matching Mac Port 1:1)
    auto make_chk = [&](int id, int x, int y, int w) -> HWND {
        HWND h = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 x, y, w, S(22), g_main.hwnd, HMENU(INT_PTR(id)), hInst, nullptr);
        set_font(h, g_font_ui);
        return h;
    };
    int col1_x = cx, col2_x = cx + S(206), col_w = S(198);
    g_main.chk_fsr1   = make_chk(ID_CHK_FSR1,   col1_x, chk_y0 + 0 * S(26), col_w);
    g_main.chk_vsync  = make_chk(ID_CHK_VSYNC,  col1_x, chk_y0 + 1 * S(26), col_w);
    g_main.chk_hud    = make_chk(ID_CHK_HUD,    col1_x, chk_y0 + 2 * S(26), col_w + S(12));
    g_main.chk_rcas   = make_chk(ID_CHK_RCAS,   col2_x, chk_y0 + 0 * S(26), col_w);
    g_main.chk_lowmem = make_chk(ID_CHK_LOWMEM, col2_x, chk_y0 + 1 * S(26), col_w);
    g_main.chk_vib    = make_chk(ID_CHK_VIB,    col2_x, chk_y0 + 2 * S(26), col_w);

    // Remember settings checkbox neatly aligned under left checkbox column
    g_main.chk_rem      = make_chk(ID_CHK_REMEMBER, col1_x, rem_y, S(240));

    // Row 1 of tools: Keybinds, Gamepad, Cheats, DLC, Patches (.pkg)
    auto make_btn = [&](int id, int x, int y, int w, int h, HFONT font) -> HWND {
        HWND b = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 x, y, w, h, g_main.hwnd, HMENU(INT_PTR(id)), hInst, nullptr);
        set_font(b, font);
        return b;
    };
    g_main.btn_keybinds = make_btn(ID_BTN_KEYBINDS, S(18),  btn_row1_y, S(104), S(28), g_font_ui);
    g_main.btn_padmap   = make_btn(ID_BTN_PADMAP,   S(128), btn_row1_y, S(98),  S(28), g_font_ui);
    g_main.btn_cheats   = make_btn(ID_BTN_CHEATS,   S(232), btn_row1_y, S(98),  S(28), g_font_ui);
    g_main.btn_dlc      = make_btn(ID_BTN_DLC,      S(336), btn_row1_y, S(106), S(28), g_font_ui);
    g_main.btn_patches  = make_btn(ID_BTN_PATCHES,  S(448), btn_row1_y, S(114), S(28), g_font_ui);

    // Row 2 of tools: Run Log, Audio Log, Captures, Saves, App Data
    g_main.btn_runlog   = make_btn(ID_BTN_RUNLOG,   S(18),  btn_row2_y, S(100), S(26), g_font_small);
    g_main.btn_audiolog = make_btn(ID_BTN_AUDIOLOG, S(124), btn_row2_y, S(100), S(26), g_font_small);
    g_main.btn_captures = make_btn(ID_BTN_CAPTURES, S(230), btn_row2_y, S(108), S(26), g_font_small);
    g_main.btn_saves    = make_btn(ID_BTN_SAVES,    S(344), btn_row2_y, S(100), S(26), g_font_small);
    g_main.btn_appdata  = make_btn(ID_BTN_APPDATA,  S(450), btn_row2_y, S(112), S(26), g_font_small);

    // Native Dialog Footer Bar
    g_main.lbl_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                                        S(20), g_main.footer_y + S(14), S(326), S(26), g_main.hwnd, HMENU(ID_LBL_STATUS), hInst, nullptr);
    set_font(g_main.lbl_status, g_font_small);

    g_main.btn_launch = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        W - S(226), g_main.footer_y + S(12), S(104), S(32), g_main.hwnd, HMENU(ID_BTN_LAUNCH), hInst, nullptr);
    set_font(g_main.btn_launch, g_font_ui);
    g_main.btn_quit = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      W - S(112), g_main.footer_y + S(12), S(92), S(32), g_main.hwnd, HMENU(ID_BTN_QUIT), hInst, nullptr);
    set_font(g_main.btn_quit, g_font_ui);

    sync_ui_texts_and_values();
    ShowWindow(g_main.hwnd, nShowCmd);
    UpdateWindow(g_main.hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(g_main.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CoUninitialize();
    return 0;
}
