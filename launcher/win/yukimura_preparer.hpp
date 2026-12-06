#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace yukimura {

struct SfoInfo {
    std::string title;
    std::string title_id;
    std::string app_ver;
    std::string content_id;
    std::string category;
    uint32_t user_params[4] = {0, 0, 0, 0};
};

struct DlcEntry {
    std::string folder_name;
    std::string title;
    std::string content_id;
    std::string title_id;
    std::string label; // 16-char ASCII entitlement label
    bool valid = false;
    std::string error;
};

struct GoldHenWrite {
    uint64_t offset = 0;
    std::vector<uint8_t> on_bytes;
    std::vector<uint8_t> off_bytes;
};

struct GoldHenMod {
    std::string uid;         // "<filename>::<index>"
    std::string name;
    std::string title_id;
    std::string version;
    std::string source_file;
    std::vector<GoldHenWrite> writes;
};

// Parse sce_sys/param.sfo
bool read_sfo(const std::filesystem::path& sfo_path, SfoInfo& out, std::string& err);

// Check if a directory is a valid extracted PS4 game folder (eboot.bin + sce_sys/param.sfo + sce_module/libc.prx)
bool is_valid_game_dir(const std::filesystem::path& dir);

// Scan extracted PS4 DLC subdirectories under dlc_dir for expected_title_id (e.g. "CUSA04918" or "CUSA04243")
std::vector<DlcEntry> scan_dlc_dir(const std::filesystem::path& dlc_dir, const std::string& expected_title_id);

// Scan standard GoldHEN .json cheat files under cheats_dir matching expected_title_id
std::vector<GoldHenMod> scan_goldhen_cheats(const std::filesystem::path& cheats_dir, const std::string& expected_title_id);

// Prepare boot-linked.bin (G3PROBE5), eboot.elf, and content.bin (G3CONT02 with enabled DLC entitlement labels).
// Skips full ELF/PRX relinking if eboot.bin SHA-256 matches out/prepared.sha256.
bool prepare_game_image(const std::filesystem::path& game_dir,
                        const std::filesystem::path& out_dir,
                        const std::function<void(const std::string&)>& progress_cb,
                        std::string& err,
                        const std::vector<std::string>& enabled_dlc_labels = {});

// Build G3PATCH2 patches.bin for CUSA04918 / CUSA04243 (unlimited FPS + internal render resolution +
// built-in verified cheats + optional user GoldHEN JSON mods).
// builtin_cheat_flags: bit0=Bushin no drain, bit1=Bushin x10 gain, bit2=Drive stock no decrease.
bool build_patches(const std::filesystem::path& elf_path,
                   const std::filesystem::path& out_path,
                   bool unlimited_fps,
                   const std::string& res_key,
                   int& out_write_count,
                   bool& out_fps_applied,
                   std::string& err,
                   uint32_t builtin_cheat_flags = 0,
                   const std::vector<GoldHenMod>& enabled_goldhen_mods = {});

// Return motion-blur-tile-aligned render size (width, height) for a resolution preset key.
std::pair<int, int> resolution_render_size(const std::string& res_key);

} // namespace yukimura
