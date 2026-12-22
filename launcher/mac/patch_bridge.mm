// SPDX-License-Identifier: GPL-2.0-or-later
// Native Cocoa Patch / Update Manager (.pkg) bridge for macOS startup dialog (PS4SettingsForm).
// Loaded ONLY during the startup settings dialog by Contents/MacOS/launcher; unset before launching the game.

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <objc/runtime.h>

#include "../common/ps4_pkg_patch.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mach-o/dyld.h>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

fs::path support_root() {
    const char* home = getenv("HOME");
    if (!home || !*home) return "/tmp/PS4Recomp";
    return fs::path(home) / "Library" / "Application Support" / "PS4Recomp";
}

fs::path patches_dir_for_tid(const std::string& tid) {
    return support_root() / "patches" / tid;
}

fs::path dlc_dir_for_tid(const std::string& tid) {
    return support_root() / "dlc" / tid;
}

fs::path disabled_file_for_tid(const std::string& tid) {
    return support_root() / "settings" / (tid + "_patches_disabled.txt");
}

std::set<std::string> load_disabled_set(const std::string& tid) {
    std::set<std::string> out;
    std::ifstream f(disabled_file_for_tid(tid));
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) out.insert(line);
    }
    return out;
}

void save_disabled_set(const std::string& tid, const std::set<std::string>& dis) {
    std::error_code ec;
    fs::path p = disabled_file_for_tid(tid);
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::trunc);
    for (const auto& s : dis) f << s << "\n";
}

bool has_enabled_patches_for_dir(const fs::path& game_dir, std::string& out_tid) {
    ps4patch::SfoMeta sfo;
    std::string err;
    if (!ps4patch::read_sfo_file(game_dir / "sce_sys" / "param.sfo", sfo, err) || sfo.title_id.empty()) {
        return false;
    }
    out_tid = sfo.title_id;
    auto dis = load_disabled_set(out_tid);
    for (const auto& pe : ps4patch::scan_patches_dir(patches_dir_for_tid(out_tid), out_tid)) {
        if (pe.valid && !dis.count(pe.folder_name)) return true;
    }
    return false;
}

// Language helper matching PS4SettingsForm uiLang popup:
// 0 = 简体中文, 1 = 繁體中文, 2 = English (falls back to system language)
int detect_ui_lang(id form) {
    @try {
        NSPopUpButton* popup = [form valueForKey:@"uiLang"];
        if ([popup isKindOfClass:[NSPopUpButton class]]) {
            NSInteger idx = [popup indexOfSelectedItem];
            NSString* title = [popup titleOfSelectedItem] ?: @"";
            if ([title containsString:@"繁"] || [title containsString:@"Trad"]) return 1;
            if ([title containsString:@"Eng"]) return 2;
            if ([title containsString:@"简"] || [title containsString:@"Simp"]) return 0;
            if (idx >= 0 && idx <= 2) return int(idx);
        }
    } @catch (...) {
    }
    NSString* lang = [[NSLocale preferredLanguages] firstObject] ?: @"en";
    if ([lang hasPrefix:@"zh-Hant"] || [lang hasPrefix:@"zh-HK"] || [lang hasPrefix:@"zh-TW"]) return 1;
    if ([lang hasPrefix:@"zh"]) return 0;
    return 2;
}

NSString* L(int lang, NSString* zhs, NSString* zht, NSString* en) {
    if (lang == 0) return zhs;
    if (lang == 1) return zht;
    return en;
}

std::string detect_form_tid(id form, std::string* out_game_dir = nullptr) {
    @try {
        NSString* dir = [form valueForKey:@"selectedGameDir"];
        if (![dir isKindOfClass:[NSString class]] || dir.length == 0) {
            NSTextField* field = [form valueForKey:@"gameDirField"];
            if ([field isKindOfClass:[NSTextField class]]) {
                dir = field.stringValue;
            }
        }
        if ([dir isKindOfClass:[NSString class]] && dir.length > 0) {
            std::string gdir = dir.UTF8String;
            if (out_game_dir) *out_game_dir = gdir;
            ps4patch::SfoMeta sfo;
            std::string err;
            if (ps4patch::read_sfo_file(fs::path(gdir) / "sce_sys" / "param.sfo", sfo, err) && !sfo.title_id.empty()) {
                return sfo.title_id;
            }
        }
    } @catch (...) {
    }
    return "CUSA04918";
}

NSButton* find_button_with_action(NSView* root, SEL action) {
    if (!root) return nil;
    if ([root isKindOfClass:[NSButton class]]) {
        NSButton* btn = (NSButton*)root;
        if (btn.action == action) return btn;
    }
    for (NSView* sub in root.subviews) {
        NSButton* found = find_button_with_action(sub, action);
        if (found) return found;
    }
    return nil;
}

} // namespace

// ============================================================================
// Native Cocoa Patch / Update Manager Dialog
// ============================================================================

@interface YukimuraPatchManagerController : NSObject <NSTableViewDataSource, NSTableViewDelegate, NSWindowDelegate>
@property (nonatomic, strong) NSWindow* window;
@property (nonatomic, strong) NSTextField* pathField;
@property (nonatomic, strong) NSTableView* tableView;
@property (nonatomic, strong) NSTextField* summaryLabel;
@property (nonatomic, strong) NSButton* importPkgBtn;
@property (nonatomic, strong) NSButton* importFolderBtn;
@property (nonatomic, strong) NSButton* removeBtn;
@property (nonatomic, strong) NSButton* openFolderBtn;
@property (nonatomic, strong) NSButton* refreshBtn;
@property (nonatomic, strong) NSButton* doneBtn;
@property (nonatomic, assign) int uiLang;
@property (nonatomic, assign) BOOL busy;
@end

@implementation YukimuraPatchManagerController {
    std::string _tid;
    std::string _baseGameDir;
    std::vector<ps4patch::PatchEntry> _entries;
    std::set<std::string> _disabled;
}

- (instancetype)initWithTitleId:(const std::string&)tid
                    baseGameDir:(const std::string&)baseDir
                         uiLang:(int)lang {
    self = [super init];
    if (self) {
        _tid = tid;
        _baseGameDir = baseDir;
        _uiLang = lang;
        _disabled = load_disabled_set(_tid);
    }
    return self;
}

- (void)setBusyState:(BOOL)busy {
    _busy = busy;
    _tableView.enabled = !busy;
    _importPkgBtn.enabled = !busy;
    _importFolderBtn.enabled = !busy;
    _removeBtn.enabled = !busy;
    _openFolderBtn.enabled = !busy;
    _refreshBtn.enabled = !busy;
    _doneBtn.enabled = !busy;
}

- (void)refreshList {
    fs::path pdir = patches_dir_for_tid(_tid);
    std::error_code ec;
    fs::create_directories(pdir, ec);
    _pathField.stringValue = [NSString stringWithUTF8String:pdir.c_str()];
    _disabled = load_disabled_set(_tid);
    _entries = ps4patch::scan_patches_dir(pdir, _tid);
    [_tableView reloadData];

    int enabledCnt = 0, invalidCnt = 0;
    bool anyModifiedEboot = false;
    std::string baseEbootSha;
    if (!_baseGameDir.empty()) {
        std::string err;
        ps4patch::file_sha256_hex(fs::path(_baseGameDir) / "eboot.bin", baseEbootSha, err);
    }

    for (const auto& pe : _entries) {
        if (!pe.valid) {
            invalidCnt++;
        } else if (!_disabled.count(pe.folder_name)) {
            enabledCnt++;
            if (pe.has_eboot && !baseEbootSha.empty()) {
                std::string psha, err;
                if (ps4patch::file_sha256_hex(pe.folder_path / "eboot.bin", psha, err) && psha != baseEbootSha) {
                    anyModifiedEboot = true;
                }
            }
        }
    }

    NSString* tidStr = [NSString stringWithUTF8String:_tid.c_str()];
    if (_entries.empty()) {
        _summaryLabel.stringValue = [NSString stringWithFormat:@"%@%@", tidStr,
            L(_uiLang,
              @"：尚未导入补丁。点击「导入 .pkg 补丁…」即可直接解包加载英文化等 PS4 更新补丁（不修改原版游戏目录）。",
              @"：尚未匯入補丁。點擊「匯入 .pkg 補丁…」即可直接解包載入英文化等 PS4 更新補丁（不修改原版遊戲目錄）。",
              @": No patches installed. Click 'Import .pkg…' to unpack PS4 update/translation .pkg patches (non-destructive).")];
    } else {
        NSMutableString* msg = [NSMutableString stringWithFormat:@"%@%@%d%@%zu%@%d%@",
            tidStr,
            L(_uiLang, @"：已启用 ", @"：已啟用 ", @": "), enabledCnt,
            L(_uiLang, @" 项补丁（共 ", @" 項補丁（共 ", @" enabled ("), _entries.size(),
            L(_uiLang, @" 项，", @" 項，", @" total, "), invalidCnt,
            L(_uiLang, @" 项无效）· 零拷贝软链覆盖", @" 項無效）· 零拷貝軟連結覆蓋", @" invalid) · Zero-copy symlink overlay")];
        if (anyModifiedEboot) {
            [msg appendString:L(_uiLang,
                @" · 注：macOS 静态重编译核心仅覆盖游戏资源文件，不执行补丁内修改的 eboot.bin 机器码",
                @" · 註：macOS 靜態重編譯核心僅覆蓋遊戲資源檔，不執行補丁內修改的 eboot.bin 機器碼",
                @" · Note: macOS AOT core applies asset overrides; modified eboot.bin code is ignored")];
        }
        _summaryLabel.stringValue = msg;
    }
}

- (void)showModal {
    NSRect frame = NSMakeRect(0, 0, 760, 440);
    _window = [[NSWindow alloc] initWithContentRect:frame
                                          styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    _window.delegate = self;
    NSString* tidStr = [NSString stringWithUTF8String:_tid.c_str()];
    _window.title = [NSString stringWithFormat:@"%@ · %@",
        L(_uiLang, @"补丁 / 更新管理 (.pkg)", @"補丁 / 更新管理 (.pkg)", @"Patch / Update Manager (.pkg)"), tidStr];
    [_window center];

    NSView* cv = _window.contentView;
    CGFloat W = frame.size.width;

    NSTextField* hdr = [NSTextField labelWithString:[NSString stringWithFormat:@"%@%@", tidStr,
        L(_uiLang,
          @" 独立补丁目录（支持直接导入 PS4 FPKG 更新包 .pkg，如英文化补丁）：",
          @" 獨立補丁目錄（支援直接匯入 PS4 FPKG 更新包 .pkg，如英文化補丁）：",
          @" Patches Folder (supports PS4 FPKG update .pkg, e.g. English translation patch):")]];
    hdr.frame = NSMakeRect(16, 404, W - 32, 20);
    hdr.font = [NSFont systemFontOfSize:13];
    [cv addSubview:hdr];

    _pathField = [[NSTextField alloc] initWithFrame:NSMakeRect(16, 374, W - 32, 24)];
    _pathField.editable = NO;
    _pathField.bezeled = YES;
    _pathField.font = [NSFont systemFontOfSize:12];
    [cv addSubview:_pathField];

    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 94, W - 32, 270)];
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    _tableView = [[NSTableView alloc] initWithFrame:scroll.bounds];
    _tableView.dataSource = self;
    _tableView.delegate = self;
    _tableView.usesAlternatingRowBackgroundColors = YES;
    _tableView.rowHeight = 22;

    auto addCol = [&](NSString* ident, NSString* title, CGFloat width) {
        NSTableColumn* col = [[NSTableColumn alloc] initWithIdentifier:ident];
        col.title = title;
        col.width = width;
        [_tableView addTableColumn:col];
    };
    addCol(@"enabled", L(_uiLang, @"启用", @"啟用", @"On"), 42);
    addCol(@"name", L(_uiLang, @"补丁名称", @"補丁名稱", @"Patch Name"), 270);
    addCol(@"ver", L(_uiLang, @"版本", @"版本", @"Ver"), 64);
    addCol(@"files", L(_uiLang, @"文件数", @"檔案數", @"Files"), 64);
    addCol(@"eboot", @"eboot", 96);
    addCol(@"status", L(_uiLang, @"状态", @"狀態", @"Status"), 176);

    scroll.documentView = _tableView;
    [cv addSubview:scroll];

    _summaryLabel = [NSTextField wrappingLabelWithString:@""];
    _summaryLabel.frame = NSMakeRect(16, 52, W - 32, 34);
    _summaryLabel.font = [NSFont systemFontOfSize:11.5];
    _summaryLabel.textColor = [NSColor secondaryLabelColor];
    [cv addSubview:_summaryLabel];

    auto makeBtn = [&](NSString* title, NSRect r, SEL act) -> NSButton* {
        NSButton* b = [NSButton buttonWithTitle:title target:self action:act];
        b.bezelStyle = NSBezelStyleRounded;
        b.frame = r;
        [cv addSubview:b];
        return b;
    };

    _importPkgBtn    = makeBtn(L(_uiLang, @"导入 .pkg 补丁…", @"匯入 .pkg 補丁…", @"Import .pkg…"), NSMakeRect(16, 14, 136, 30), @selector(onImportPkg:));
    _importFolderBtn = makeBtn(L(_uiLang, @"导入文件夹…", @"匯入資料夾…", @"Import Folder…"), NSMakeRect(158, 14, 118, 30), @selector(onImportFolder:));
    _removeBtn       = makeBtn(L(_uiLang, @"移除选中", @"移除選取", @"Remove"), NSMakeRect(282, 14, 92, 30), @selector(onRemove:));
    _openFolderBtn   = makeBtn(L(_uiLang, @"打开目录", @"開啟目錄", @"Open Folder"), NSMakeRect(380, 14, 102, 30), @selector(onOpenFolder:));
    _refreshBtn      = makeBtn(L(_uiLang, @"刷新", @"重新整理", @"Refresh"), NSMakeRect(488, 14, 78, 30), @selector(onRefresh:));
    _doneBtn         = makeBtn(L(_uiLang, @"完成", @"完成", @"Done"), NSMakeRect(W - 104, 14, 88, 30), @selector(onDone:));
    _doneBtn.keyEquivalent = @"\r";

    [self refreshList];
    [NSApp runModalForWindow:_window];
    [_window orderOut:nil];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView {
    (void)tableView;
    return NSInteger(_entries.size());
}

- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)col row:(NSInteger)row {
    if (row < 0 || size_t(row) >= _entries.size()) return nil;
    const auto& pe = _entries[size_t(row)];
    bool isOn = pe.valid && !_disabled.count(pe.folder_name);

    if ([col.identifier isEqualToString:@"enabled"]) {
        NSButton* chk = [tableView makeViewWithIdentifier:@"chk" owner:self];
        if (!chk) {
            chk = [NSButton checkboxWithTitle:@"" target:self action:@selector(onToggleCheck:)];
            chk.identifier = @"chk";
        }
        chk.tag = row;
        chk.enabled = pe.valid && !_busy;
        chk.state = isOn ? NSControlStateValueOn : NSControlStateValueOff;
        return chk;
    }

    NSTextField* tf = [tableView makeViewWithIdentifier:@"cell" owner:self];
    if (!tf) {
        tf = [NSTextField labelWithString:@""];
        tf.identifier = @"cell";
        tf.lineBreakMode = NSLineBreakByTruncatingTail;
        tf.font = [NSFont systemFontOfSize:12];
    }
    if ([col.identifier isEqualToString:@"name"]) {
        tf.stringValue = [NSString stringWithUTF8String:pe.title.c_str()];
    } else if ([col.identifier isEqualToString:@"ver"]) {
        tf.stringValue = [NSString stringWithUTF8String:(pe.app_ver.empty() ? "-" : pe.app_ver).c_str()];
    } else if ([col.identifier isEqualToString:@"files"]) {
        tf.stringValue = [NSString stringWithFormat:@"%zu", pe.file_count];
    } else if ([col.identifier isEqualToString:@"eboot"]) {
        tf.stringValue = pe.has_eboot ? L(_uiLang, @"含 eboot", @"含 eboot", @"eboot+assets")
                                      : L(_uiLang, @"仅资源", @"僅資源", @"Assets only");
    } else if ([col.identifier isEqualToString:@"status"]) {
        if (pe.valid) {
            tf.stringValue = isOn ? L(_uiLang, @"已启用", @"已啟用", @"Enabled")
                                  : L(_uiLang, @"已禁用", @"已停用", @"Disabled");
        } else {
            tf.stringValue = [NSString stringWithFormat:@"%@%s",
                L(_uiLang, @"无效: ", @"無效: ", @"Invalid: "), pe.error.c_str()];
        }
    }
    return tf;
}

- (void)onToggleCheck:(NSButton*)sender {
    NSInteger row = sender.tag;
    if (row < 0 || size_t(row) >= _entries.size()) return;
    const auto& pe = _entries[size_t(row)];
    if (!pe.valid) return;
    if (sender.state == NSControlStateValueOn) _disabled.erase(pe.folder_name);
    else _disabled.insert(pe.folder_name);
    save_disabled_set(_tid, _disabled);
    [self refreshList];
}

- (void)onImportPkg:(id)sender {
    (void)sender;
    if (_busy) return;
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    panel.message = L(_uiLang, @"选择 PS4 补丁 / 更新包 (.pkg)", @"選擇 PS4 補丁 / 更新包 (.pkg)", @"Select PS4 Patch / Update Package (.pkg)");
    if (@available(macOS 11.0, *)) {
        UTType* pkgType = [UTType typeWithFilenameExtension:@"pkg"];
        if (pkgType) panel.allowedContentTypes = @[pkgType];
    }
    if ([panel runModal] != NSModalResponseOK || !panel.URL) return;

    fs::path pkgPath = panel.URL.path.UTF8String;
    ps4patch::PkgSummary sum;
    std::string err;
    if (!ps4patch::inspect_pkg(pkgPath, sum, err)) {
        NSAlert* a = [[NSAlert alloc] init];
        a.alertStyle = NSAlertStyleWarning;
        a.messageText = L(_uiLang, @"无效的 PKG 文件", @"無效的 PKG 檔案", @"Invalid PKG");
        a.informativeText = [NSString stringWithFormat:@"%@%s",
            L(_uiLang, @"无法识别为有效的 PS4 .pkg 文件：\n", @"無法識別為有效的 PS4 .pkg 檔案：\n", @"Not a valid PS4 .pkg file:\n"),
            err.c_str()];
        [a runModal];
        return;
    }

    std::string targetTid = !sum.title_id.empty() ? sum.title_id : _tid;
    bool intoDlc = sum.is_dlc;
    if (intoDlc) {
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = L(_uiLang, @"检测到 DLC 包", @"偵測到 DLC 包", @"DLC Package Detected");
        a.informativeText = [NSString stringWithFormat:@"%@%s%@",
            L(_uiLang, @"该 .pkg 是 DLC 包 (CATEGORY=ac，适用于 ", @"該 .pkg 是 DLC 包 (CATEGORY=ac，適用於 ", @"This .pkg is a DLC package (CATEGORY=ac, for "),
            targetTid.c_str(),
            L(_uiLang, @")。是否直接解包到对应版本的 DLC 目录？", @")。是否直接解包到對應版本的 DLC 目錄？", @"). Extract it into the DLC folder for this Title ID?")];
        [a addButtonWithTitle:L(_uiLang, @"确定", @"確定", @"OK")];
        [a addButtonWithTitle:L(_uiLang, @"取消", @"取消", @"Cancel")];
        if ([a runModal] != NSAlertFirstButtonReturn) return;
    } else if (!sum.title_id.empty() && sum.title_id != _tid) {
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = L(_uiLang, @"版本不匹配提醒", @"版本不符提醒", @"Title ID Mismatch");
        a.informativeText = [NSString stringWithFormat:@"%@%s%@%s%@%s%@",
            L(_uiLang, @"该补丁适用于 ", @"該補丁適用於 ", @"This patch targets "), sum.title_id.c_str(),
            L(_uiLang, @"，而当前所选游戏为 ", @"，而目前所選遊戲為 ", @", while your current game is "), _tid.c_str(),
            L(_uiLang, @"。\n是否仍解包保存到 ", @"。\n是否仍解包儲存至 ", @".\nExtract into the "), sum.title_id.c_str(),
            L(_uiLang, @" 专属补丁目录中？", @" 專屬補丁目錄中？", @" patches folder anyway?")];
        [a addButtonWithTitle:L(_uiLang, @"继续导入", @"繼續匯入", @"Import Anyway")];
        [a addButtonWithTitle:L(_uiLang, @"取消", @"取消", @"Cancel")];
        if ([a runModal] != NSAlertFirstButtonReturn) return;
    }

    std::string rawName = pkgPath.stem().string();
    if (!sum.app_ver.empty() && rawName.find(sum.app_ver) == std::string::npos) {
        rawName += "_v" + sum.app_ver;
    }
    std::string folderName = ps4patch::sanitize_folder_name(rawName);
    fs::path destRoot = intoDlc ? dlc_dir_for_tid(targetTid) : patches_dir_for_tid(targetTid);
    fs::path destDir = destRoot / folderName;

    [self setBusyState:YES];
    _summaryLabel.stringValue = L(_uiLang, @"正在解包 .pkg 补丁，请稍候…", @"正在解包 .pkg 補丁，請稍候…", @"Extracting .pkg patch, please wait…");

    int lang = _uiLang;
    std::string curTid = _tid;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string tmpErr;
        ps4patch::safe_remove_overlay_dir(destDir, tmpErr);
        std::string exErr;
        __block int lastPct = -1;
        bool ok = ps4patch::extract_pkg(
            pkgPath, destDir,
            ^(const std::string& item, double frac) {
                int pct = std::clamp(int(frac * 100.0), 0, 100);
                if (pct != lastPct) {
                    lastPct = pct;
                    NSString* msg = [NSString stringWithFormat:@"%@%d%%): %s",
                        L(lang, @"正在解包 .pkg (", @"正在解包 .pkg (", @"Extracting .pkg ("), pct, item.c_str()];
                    dispatch_async(dispatch_get_main_queue(), ^{
                        self.summaryLabel.stringValue = msg;
                    });
                }
            },
            exErr);
        if (!ok) {
            std::string rmErr;
            ps4patch::safe_remove_overlay_dir(destDir, rmErr);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [self setBusyState:NO];
            if (!ok) {
                NSAlert* a = [[NSAlert alloc] init];
                a.alertStyle = NSAlertStyleCritical;
                a.messageText = L(lang, @"导入失败", @"匯入失敗", @"Import Failed");
                a.informativeText = [NSString stringWithFormat:@"%@%s",
                    L(lang, @"解包 .pkg 失败：\n", @"解包 .pkg 失敗：\n", @"Failed to extract .pkg:\n"), exErr.c_str()];
                [a runModal];
            } else if (intoDlc) {
                NSAlert* a = [[NSAlert alloc] init];
                a.messageText = L(lang, @"DLC 导入成功", @"DLC 匯入成功", @"DLC Imported");
                a.informativeText = [NSString stringWithFormat:@"%@%s / %s%@",
                    L(lang, @"已解包到 DLC 目录 (", @"已解包到 DLC 目錄 (", @"Extracted into DLC folder ("),
                    targetTid.c_str(), folderName.c_str(),
                    L(lang, @")，请在「DLC 管理…」中启用。", @")，請在「DLC 管理…」中啟用。", @"). Enable it in Manage DLC.")];
                [a runModal];
            } else if (targetTid != curTid) {
                NSAlert* a = [[NSAlert alloc] init];
                a.messageText = L(lang, @"补丁导入成功", @"補丁匯入成功", @"Patch Imported");
                a.informativeText = [NSString stringWithFormat:@"%@%s%@",
                    L(lang, @"已解包至 ", @"已解包至 ", @"Extracted to "), targetTid.c_str(),
                    L(lang, @" 专属补丁目录，切换到该版本后将自动生效。", @" 專屬補丁目錄，切換至該版本後將自動生效。", @" patches folder; it will activate when that version is selected.")];
                [a runModal];
            } else {
                self->_disabled.erase(folderName);
                save_disabled_set(curTid, self->_disabled);
            }
            [self refreshList];
        });
    });
}

- (void)onImportFolder:(id)sender {
    (void)sender;
    if (_busy) return;
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = NO;
    if ([panel runModal] != NSModalResponseOK || !panel.URL) return;

    fs::path src = panel.URL.path.UTF8String;
    std::error_code ec;
    if (!fs::is_regular_file(src / "sce_sys" / "param.sfo", ec) &&
        !fs::is_directory(src / "nativePS4", ec) &&
        !fs::is_regular_file(src / "eboot.bin", ec)) {
        NSAlert* a = [[NSAlert alloc] init];
        a.alertStyle = NSAlertStyleWarning;
        a.messageText = L(_uiLang, @"无效的补丁目录", @"無效的補丁目錄", @"Invalid Patch Folder");
        a.informativeText = L(_uiLang,
            @"所选文件夹中未找到 sce_sys/param.sfo、nativePS4 目录或 eboot.bin。",
            @"所選資料夾中未找到 sce_sys/param.sfo、nativePS4 目錄或 eboot.bin。",
            @"Selected folder does not contain sce_sys/param.sfo, nativePS4/, or eboot.bin.");
        [a runModal];
        return;
    }

    std::string targetTid = _tid;
    ps4patch::SfoMeta sfo;
    std::string err;
    if (ps4patch::read_sfo_file(src / "sce_sys" / "param.sfo", sfo, err) && !sfo.title_id.empty()) {
        targetTid = sfo.title_id;
    }
    std::string fname = ps4patch::sanitize_folder_name(src.filename().string());
    fs::path destDir = patches_dir_for_tid(targetTid) / fname;
    if (!fs::equivalent(src, destDir, ec)) {
        if (!ps4patch::import_patch_folder(src, destDir, err)) {
            NSAlert* a = [[NSAlert alloc] init];
            a.alertStyle = NSAlertStyleCritical;
            a.messageText = L(_uiLang, @"导入失败", @"匯入失敗", @"Import Failed");
            a.informativeText = [NSString stringWithUTF8String:err.c_str()];
            [a runModal];
            return;
        }
    }
    _disabled.erase(fname);
    save_disabled_set(targetTid, _disabled);
    [self refreshList];
}

- (void)onRemove:(id)sender {
    (void)sender;
    if (_busy) return;
    NSInteger row = _tableView.selectedRow;
    if (row < 0 || size_t(row) >= _entries.size()) return;
    const auto& pe = _entries[size_t(row)];
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = L(_uiLang, @"确认移除", @"確認移除", @"Confirm Remove");
    a.informativeText = [NSString stringWithFormat:@"%@%s%@",
        L(_uiLang, @"确定要移除补丁「", @"確定要移除補丁「", @"Remove patch '"), pe.title.c_str(),
        L(_uiLang, @"」吗？（仅删除解包后的补丁副本，不影响原版游戏目录）",
                   @"」嗎？（僅刪除解包後的補丁副本，不影響原版遊戲目錄）",
                   @"'? (Only deletes the unpacked patch copy; base game folder is untouched.)")];
    [a addButtonWithTitle:L(_uiLang, @"移除", @"移除", @"Remove")];
    [a addButtonWithTitle:L(_uiLang, @"取消", @"取消", @"Cancel")];
    if ([a runModal] != NSAlertFirstButtonReturn) return;
    std::string err;
    ps4patch::safe_remove_overlay_dir(pe.folder_path, err);
    _disabled.erase(pe.folder_name);
    save_disabled_set(_tid, _disabled);
    [self refreshList];
}

- (void)onOpenFolder:(id)sender {
    (void)sender;
    fs::path pdir = patches_dir_for_tid(_tid);
    std::error_code ec;
    fs::create_directories(pdir, ec);
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:pdir.c_str()]]];
}

- (void)onRefresh:(id)sender {
    (void)sender;
    [self refreshList];
}

- (void)onDone:(id)sender {
    (void)sender;
    if (_busy) return;
    [NSApp stopModal];
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
    (void)sender;
    if (_busy) return NO;
    [NSApp stopModal];
    return YES;
}

@end

// ============================================================================
// Startup Dialog UI Injection + CUSA04918 Overlay Handoff
// ============================================================================

@interface YukimuraPatchButtonProxy : NSObject
@property (nonatomic, weak) id settingsForm;
@property (nonatomic, weak) NSButton* patchButton;
@end

@implementation YukimuraPatchButtonProxy
- (void)openPatchManager:(id)sender {
    (void)sender;
    if (!_settingsForm) return;
    int lang = detect_ui_lang(_settingsForm);
    std::string baseDir;
    std::string tid = detect_form_tid(_settingsForm, &baseDir);
    YukimuraPatchManagerController* ctrl = [[YukimuraPatchManagerController alloc] initWithTitleId:tid
                                                                                       baseGameDir:baseDir
                                                                                            uiLang:lang];
    [ctrl showModal];
}
@end

static IMP g_orig_runModal = nullptr;
static bool g_pending_cusa04918_handoff = false;
static std::string g_pending_cusa04918_dir;

static NSModalResponse swizzled_runModal(NSAlert* self, SEL _cmd) {
    YukimuraPatchButtonProxy* proxy = nil;
    id settingsForm = nil;

    NSButton* dlcBtn = find_button_with_action(self.accessoryView, @selector(openDlcManager:));
    if (dlcBtn && dlcBtn.target &&
        [NSStringFromClass([dlcBtn.target class]) isEqualToString:@"PS4SettingsForm"]) {
        settingsForm = dlcBtn.target;
        BOOL inGame = NO;
        @try { inGame = [[settingsForm valueForKey:@"inGame"] boolValue]; } @catch (...) {}

        if (!inGame) {
            int lang = detect_ui_lang(settingsForm);
            proxy = [[YukimuraPatchButtonProxy alloc] init];
            proxy.settingsForm = settingsForm;

            NSButton* patchBtn = [NSButton buttonWithTitle:L(lang, @"补丁/更新…", @"補丁/更新…", @"Patches…")
                                                    target:proxy
                                                    action:@selector(openPatchManager:)];
            patchBtn.bezelStyle = dlcBtn.bezelStyle;
            patchBtn.font = dlcBtn.font;
            patchBtn.controlSize = dlcBtn.controlSize;
            proxy.patchButton = patchBtn;

            NSView* parent = dlcBtn.superview;
            if ([parent isKindOfClass:[NSStackView class]]) {
                NSStackView* toolsRow = (NSStackView*)parent;
                // Move the "Remember" checkbox out of the 4-item tools row into the left checkbox column
                // (or a dedicated row right above toolsRow) so all 4 buttons fit comfortably inside 430pt!
                NSButton* remBtn = nil;
                @try {
                    id r = [settingsForm valueForKey:@"remember"];
                    if ([r isKindOfClass:[NSButton class]]) remBtn = (NSButton*)r;
                } @catch (...) {}

                if (remBtn && remBtn.superview == toolsRow) {
                    [toolsRow removeArrangedSubview:remBtn];
                    [remBtn removeFromSuperview];

                    // Place rememberBtn at the bottom of the left checkbox column (or directly above toolsRow)
                    BOOL placedInCheckCol = NO;
                    if ([self.accessoryView isKindOfClass:[NSStackView class]]) {
                        NSStackView* rootStack = (NSStackView*)self.accessoryView;
                        NSUInteger toolsIdx = [rootStack.arrangedSubviews indexOfObject:toolsRow];
                        if (toolsIdx != NSNotFound && toolsIdx > 0) {
                            NSView* prevView = rootStack.arrangedSubviews[toolsIdx - 1];
                            if ([prevView isKindOfClass:[NSStackView class]]) {
                                NSStackView* chkGrid = (NSStackView*)prevView;
                                if (chkGrid.arrangedSubviews.count >= 2 &&
                                    [chkGrid.arrangedSubviews[0] isKindOfClass:[NSStackView class]]) {
                                    NSStackView* leftCol = (NSStackView*)chkGrid.arrangedSubviews[0];
                                    [leftCol addArrangedSubview:remBtn];
                                    placedInCheckCol = YES;
                                }
                            }
                        }
                        if (!placedInCheckCol) {
                            if (toolsIdx != NSNotFound) {
                                [rootStack insertArrangedSubview:remBtn atIndex:toolsIdx];
                            } else {
                                [rootStack addArrangedSubview:remBtn];
                            }
                        }
                        // Grow rootStack height cleanly for the extra checkbox line (no clipping!)
                        NSRect rf = rootStack.frame;
                        rf.size.height += 24.0;
                        rootStack.frame = rf;
                        for (NSLayoutConstraint* c in rootStack.constraints) {
                            if (c.firstItem == rootStack && c.firstAttribute == NSLayoutAttributeHeight && c.secondItem == nil) {
                                c.constant += 24.0;
                            }
                        }
                    }
                }

                // Append Patches button cleanly right next to Manage DLC... (now 4 buttons total, fits <= 430pt!)
                patchBtn.translatesAutoresizingMaskIntoConstraints = NO;
                [toolsRow addArrangedSubview:patchBtn];
            } else if (parent) {
                NSRect df = dlcBtn.frame;
                CGFloat pw = std::max<CGFloat>(df.size.width, 96.0);
                patchBtn.frame = NSMakeRect(NSMaxX(df) + 8.0, df.origin.y, pw, df.size.height);
                [parent addSubview:patchBtn];
            }
            // Keep proxy alive for the lifetime of patchBtn
            objc_setAssociatedObject(patchBtn, "yukimura_patch_proxy", proxy, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    }

    auto origFn = reinterpret_cast<NSModalResponse (*)(id, SEL)>(g_orig_runModal);
    NSModalResponse resp = origFn(self, _cmd);

    // If user clicked Launch on CUSA04918 and patches are enabled, schedule handoff to launcher
    // so the actual game process runs with PS4_APP_DIR=<merged_overlay> and zero injected dylibs!
    if (settingsForm && resp == NSAlertFirstButtonReturn) {
        std::string gdir;
        std::string tid = detect_form_tid(settingsForm, &gdir);
        if (tid == "CUSA04918" && !gdir.empty()) {
            std::string detected;
            if (has_enabled_patches_for_dir(fs::path(gdir), detected) && getenv("PS4_DISPATCH_FILE")) {
                g_pending_cusa04918_handoff = true;
                g_pending_cusa04918_dir = gdir;
            }
        }
    }
    return resp;
}

// Intercept setenv("PS4_APP_DIR", ...) after PS4SettingsForm finishes saving settings for CUSA04918
static void trigger_cusa04918_handoff_if_pending() {
    if (!g_pending_cusa04918_handoff) return;
    const char* disp = getenv("PS4_DISPATCH_FILE");
    if (!disp || !*disp) return;
    g_pending_cusa04918_handoff = false;

    char exec_path[2048] = {0};
    uint32_t sz = sizeof(exec_path);
    if (_NSGetExecutablePath(exec_path, &sz) == 0) {
        char canon[2048];
        const char* self_bin = realpath(exec_path, canon) ? canon : exec_path;
        FILE* f = fopen(disp, "w");
        if (f) {
            fprintf(f, "%s\n%s\n", self_bin, g_pending_cusa04918_dir.c_str());
            fclose(f);
            _exit(42);
        }
    }
}

// Interpose setenv via dyld __DATA,__interpose so CUSA04918 hands off right after settings are saved
extern "C" int hooked_setenv(const char* name, const char* value, int overwrite) {
    int r = setenv(name, value, overwrite);
    if (g_pending_cusa04918_handoff && name &&
        (strcmp(name, "PS4_DLC_DIR") == 0 || strcmp(name, "PS4_APP_DIR") == 0)) {
        trigger_cusa04918_handoff_if_pending();
    }
    return r;
}

__attribute__((used, section("__DATA,__interpose")))
static struct {
    const void* replacement;
    const void* original;
} kSetenvInterpose = {
    reinterpret_cast<const void*>(&hooked_setenv),
    reinterpret_cast<const void*>(&setenv),
};

__attribute__((constructor))
static void yukimura_patch_bridge_init() {
    if (getenv("PS4_SKIP_STARTUP_DIALOG")) return;
    Method m = class_getInstanceMethod([NSAlert class], @selector(runModal));
    if (m) {
        g_orig_runModal = method_setImplementation(m, reinterpret_cast<IMP>(swizzled_runModal));
    }
}
