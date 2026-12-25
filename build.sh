#!/bin/sh
# 在 Linux 上交叉編譯。需要：g++ g++-mingw-w64-i686 g++-mingw-w64-x86-64 nsis
# 主程式為 32 位元，Windows 7 至 11（32／64 位元）都可執行。
# 鍵盤清單元件會載入到其他程式裡，所以 32、64 位元各需一份。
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
for t in "i686 32" "x86_64 64"; do
    set -- $t
    $1-w64-mingw32-windres -I src src/tip.rc -o "$OUT/tip$2.o" --include-dir=src
    $1-w64-mingw32-g++ -std=c++17 -Os -Wall -Wextra -Wno-non-virtual-dtor -fno-exceptions -fno-rtti \
        -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
        src/tip.cpp src/tip.def "$OUT/tip$2.o" -o "$OUT/QuickTip$2.dll" \
        -shared -static -s -Wl,--enable-stdcall-fixup,--dynamicbase,--nxcompat -lole32 -luuid -ladvapi32
done
makensis -V2 -DTIPDIR="$OUT" -INPUTCHARSET UTF8 installer.nsi
ls -l release
