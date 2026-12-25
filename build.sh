#!/bin/sh
# 在 Linux 上交叉編譯。需要：g++ g++-mingw-w64-i686 nsis
# 產生 32 位元程式，Windows 7 至 11（32／64 位元）都可執行。
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
mkdir -p release

g++ -std=c++17 -Wall -Wextra tests/engine_test.cpp src/engine.cpp -o "$OUT/test"
"$OUT/test" data/quick.txt data/phrases.txt

i686-w64-mingw32-windres -I src src/app.rc -o "$OUT/app.o" --include-dir=src
i686-w64-mingw32-g++ -std=c++17 -Os -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type \
    -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
    src/main.cpp src/engine.cpp "$OUT/app.o" -o release/QuickIME.exe \
    -municode -mwindows -static -s -Wl,--dynamicbase,--nxcompat -lgdi32 -lshell32 -ladvapi32
makensis -V2 -INPUTCHARSET UTF8 installer.nsi
ls -l release
