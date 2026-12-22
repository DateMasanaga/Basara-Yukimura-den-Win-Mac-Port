// SPDX-License-Identifier: GPL-2.0-or-later
// macOS app bundle launcher with automatic PS4 FPKG patch overlay support (CUSA04918 / CUSA04243).

#include "../common/ps4_pkg_patch.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <libgen.h>
#include <mach-o/dyld.h>
#include <set>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;
namespace fs = std::filesystem;

namespace {

void strip_eol(std::string& s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
}

fs::path ps4recomp_support_dir() {
    const char* home = getenv("HOME");
    if (!home || !*home) return "/tmp/PS4Recomp";
    return fs::path(home) / "Library" / "Application Support" / "PS4Recomp";
}

std::set<std::string> load_disabled_patches(const std::string& tid) {
    std::set<std::string> dis;
    fs::path p = ps4recomp_support_dir() / "settings" / (tid + "_patches_disabled.txt");
    std::ifstream f(p);
    std::string line;
    while (std::getline(f, line)) {
        strip_eol(line);
        if (!line.empty()) dis.insert(line);
    }
    return dis;
}

fs::path resolve_effective_app_dir(const fs::path& base_dir) {
    ps4patch::SfoMeta sfo;
    std::string err;
    if (!ps4patch::read_sfo_file(base_dir / "sce_sys" / "param.sfo", sfo, err) || sfo.title_id.empty()) {
        return base_dir;
    }
    fs::path patches_dir = ps4recomp_support_dir() / "patches" / sfo.title_id;
    auto entries = ps4patch::scan_patches_dir(patches_dir, sfo.title_id);
    auto disabled = load_disabled_patches(sfo.title_id);
    std::vector<fs::path> enabled;
    for (const auto& pe : entries) {
        if (pe.valid && !disabled.count(pe.folder_name)) {
            enabled.push_back(pe.folder_path);
        }
    }
    if (enabled.empty()) {
        return base_dir;
    }

    fs::path merged_dir = ps4recomp_support_dir() / "merged" / sfo.title_id;
    ps4patch::OverlayStats stats;
    if (!ps4patch::build_merged_overlay(base_dir, enabled, merged_dir, stats, err)) {
        fprintf(stderr, "[launcher] overlay build failed for %s: %s (falling back to base dir)\n",
                sfo.title_id.c_str(), err.c_str());
        return base_dir;
    }
    fprintf(stderr, "[launcher] mounted patch overlay for %s (%zu patched files, %zu linked dirs, %zu linked files, cached=%d)\n",
            sfo.title_id.c_str(), stats.patched_files, stats.linked_dirs, stats.linked_files, stats.reused_cache ? 1 : 0);
    return merged_dir;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    char exec_path[2048] = {0};
    uint32_t sz = sizeof(exec_path);
    if (_NSGetExecutablePath(exec_path, &sz) != 0) {
        return 1;
    }
    char canon[2048];
    const char* src = realpath(exec_path, canon) ? canon : exec_path;
    fs::path exe_dir = fs::path(src).parent_path();
    fs::path eboot_path = exe_dir / "eboot";
    fs::path bridge_dylib = exe_dir.parent_path() / "Frameworks" / "libyukimura_patch_bridge.dylib";

    char dispatch_file[256];
    snprintf(dispatch_file, sizeof(dispatch_file), "/tmp/ps4_dispatch_%ld.txt", (long)getpid());
    unlink(dispatch_file);
    setenv("PS4_DISPATCH_FILE", dispatch_file, 1);

    // Load native Cocoa Patch Manager UI bridge ONLY during the startup settings dialog
    std::string bridge_str;
    if (access(bridge_dylib.c_str(), R_OK) == 0) {
        bridge_str = bridge_dylib.string();
        setenv("DYLD_INSERT_LIBRARIES", bridge_str.c_str(), 1);
    }

    std::string eboot_str = eboot_path.string();
    char* child_argv[] = {eboot_str.data(), nullptr};
    pid_t pid = 0;
    int err = posix_spawn(&pid, eboot_str.c_str(), nullptr, nullptr, child_argv, environ);
    if (err != 0) {
        fprintf(stderr, "[launcher] posix_spawn(%s) failed: %s\n", eboot_str.c_str(), strerror(err));
        return 1;
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }

    if (WIFEXITED(status) && WEXITSTATUS(status) == 42) {
        std::string target_bin, game_dir;
        std::ifstream f(dispatch_file);
        if (f) {
            std::getline(f, target_bin);
            std::getline(f, game_dir);
            strip_eol(target_bin);
            strip_eol(game_dir);
        }
        unlink(dispatch_file);
        unsetenv("PS4_DISPATCH_FILE");
        unsetenv("DYLD_INSERT_LIBRARIES");

        if (!target_bin.empty() && access(target_bin.c_str(), X_OK) == 0) {
            if (!game_dir.empty()) {
                fs::path effective_dir = resolve_effective_app_dir(fs::path(game_dir));
                setenv("PS4_APP_DIR", effective_dir.c_str(), 1);
            }
            setenv("PS4_SKIP_STARTUP_DIALOG", "1", 1);
            char* next_argv[] = {target_bin.data(), nullptr};
            execv(target_bin.c_str(), next_argv);
            fprintf(stderr, "[launcher] execv(%s) failed: %s\n", target_bin.c_str(), strerror(errno));
            return 1;
        }
    }

    unlink(dispatch_file);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 0;
}
