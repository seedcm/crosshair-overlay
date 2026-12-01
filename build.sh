#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

if [[ -n "${MINGW_BIN:-}" ]]; then
    CXX="${CXX:-${MINGW_BIN%/}/x86_64-w64-mingw32-clang++}"
    WINDRES="${WINDRES:-${MINGW_BIN%/}/x86_64-w64-mingw32-windres}"
else
    CXX="${CXX:-x86_64-w64-mingw32-g++}"
    WINDRES="${WINDRES:-x86_64-w64-mingw32-windres}"
fi

if ! command -v "$CXX" >/dev/null 2>&1; then
    echo "error: C++ compiler not found: $CXX" >&2
    echo "Set MINGW_BIN to a MinGW-w64/LLVM-MinGW bin directory, or set CXX and WINDRES." >&2
    exit 1
fi
if ! command -v "$WINDRES" >/dev/null 2>&1; then
    echo "error: resource compiler not found: $WINDRES" >&2
    exit 1
fi

mkdir -p build dist

echo "Compiling resources..."
"$WINDRES" -I src -O coff app.rc build/app.res.o

echo "Compiling Windows executable..."
"$CXX" \
    -std=c++17 \
    -O2 \
    -Wall \
    -Wextra \
    -Wpedantic \
    -DUNICODE \
    -D_UNICODE \
    -D_WIN32_WINNT=0x0A00 \
    -DWINVER=0x0A00 \
    -finput-charset=UTF-8 \
    -DWIN32_LEAN_AND_MEAN \
    -DNOMINMAX \
    -Isrc \
    -mwindows \
    src/main.cpp \
    src/config.cpp \
    src/renderer.cpp \
    build/app.res.o \
    -o dist/Crosshair.exe \
    -static \
    -Wl,--gc-sections \
    -lcomctl32 \
    -lcomdlg32 \
    -lmsimg32 \
    -lshell32 \
    -luser32 \
    -lgdi32

STRIP="${MINGW_BIN%/}/x86_64-w64-mingw32-strip"
if command -v x86_64-w64-mingw32-strip >/dev/null 2>&1; then
    x86_64-w64-mingw32-strip --strip-all dist/Crosshair.exe
elif [[ -x "$STRIP" ]]; then
    "$STRIP" --strip-all dist/Crosshair.exe
fi

echo "Built: $(pwd)/dist/Crosshair.exe"
ls -lh dist/Crosshair.exe
