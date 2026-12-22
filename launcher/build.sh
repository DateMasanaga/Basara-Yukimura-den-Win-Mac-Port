#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUT_DIR="${1:-$ROOT_DIR/dist}"
mkdir -p "$OUT_DIR/mac" "$OUT_DIR/win"

echo "==> Building macOS arm64 launcher & Cocoa patch bridge..."
clang++ -std=c++17 -O2 -Wall -Wextra -arch arm64 -mmacosx-version-min=12.0 \
    -I"$ROOT_DIR/common" \
    "$ROOT_DIR/mac/mac_launcher.cpp" "$ROOT_DIR/common/ps4_pkg_patch.cpp" \
    -o "$OUT_DIR/mac/launcher"

clang++ -std=c++17 -O2 -Wall -Wextra -arch arm64 -mmacosx-version-min=12.0 \
    -fobjc-arc -dynamiclib -framework Cocoa -framework UniformTypeIdentifiers \
    -I"$ROOT_DIR/common" \
    "$ROOT_DIR/mac/patch_bridge.mm" "$ROOT_DIR/common/ps4_pkg_patch.cpp" \
    -install_name @executable_path/../Frameworks/libyukimura_patch_bridge.dylib \
    -o "$OUT_DIR/mac/libyukimura_patch_bridge.dylib"

codesign --force --sign - "$OUT_DIR/mac/launcher" "$OUT_DIR/mac/libyukimura_patch_bridge.dylib"

MINGW_CXX="${MINGW_CXX:-x86_64-w64-mingw32-g++}"
MINGW_WINDRES="${MINGW_WINDRES:-x86_64-w64-mingw32-windres}"
if command -v "$MINGW_CXX" >/dev/null 2>&1; then
    echo "==> Building Windows x86-64 native launcher..."
    (
        cd "$ROOT_DIR/win"
        "$MINGW_WINDRES" yukimura_win_ui.rc -O coff -o "$OUT_DIR/win/yukimura_win_ui.res"
        "$MINGW_CXX" -std=c++17 -O2 -s -Wall -Wextra -municode -mwindows \
            -static -static-libgcc -static-libstdc++ \
            -I../common yukimura_win_ui.cpp yukimura_preparer.cpp ../common/ps4_pkg_patch.cpp \
            "$OUT_DIR/win/yukimura_win_ui.res" \
            -o "$OUT_DIR/win/戰國BASARA 真田幸村傳.exe" \
            -lcomctl32 -lole32 -luuid -lshell32 -lgdi32 -luser32 -lcomdlg32
        rm -f "$OUT_DIR/win/yukimura_win_ui.res"
    )
else
    echo "Skipping Windows build ($MINGW_CXX not found in PATH)"
fi

echo "==> Build complete: $OUT_DIR"
