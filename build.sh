#!/bin/sh
# 在 Linux 上交叉編譯。需要：g++ g++-mingw-w64-i686 g++-mingw-w64-x86-64 nsis
# 輸入法會載入到其他程式裡，所以 32、64 位元各需一份。支援 Windows 7 至 11。
set -e
cd "$(dirname "$0")"
OUT=${OUT:-build}
mkdir -p release "$OUT"
jobs=

g++ -std=c++17 -O1 -Wall -Wextra tests/engine_test.cpp src/engine.cpp src/simplify.cpp src/handwriting.cpp -o "$OUT/test"
"$OUT/test" data/quick.txt data/phrases.txt data/simplified.txt data/handwriting.dat
cp data/handwriting.dat "$OUT/"

for t in "i686 32" "x86_64 64"; do
    set -- $t
    $1-w64-mingw32-windres -I src src/tip.rc -o "$OUT/tip$2.o" --include-dir=src
    $1-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Wno-non-virtual-dtor -Wno-delete-non-virtual-dtor \
        -Wno-missing-field-initializers -Wno-unknown-pragmas -fno-exceptions -fno-rtti \
        -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
        src/dll.cpp src/tip.cpp src/ui.cpp src/engine.cpp src/simplify.cpp src/lookup.cpp src/handwriting.cpp src/tip.def "$OUT/tip$2.o" -o "$OUT/QuickTip$2.dll" \
        -shared -static -s -Wl,--enable-stdcall-fixup,--dynamicbase,--nxcompat \
        -lole32 -loleaut32 -luuid -lgdi32 -ladvapi32 &
    jobs="$jobs $!"
done
for j in $jobs; do wait "$j"; done
jobs=
test -f "$OUT/QuickTip32.dll" && test -f "$OUT/QuickTip64.dll"

# 端對端測試程式，需在 Windows 或 Wine 執行（見 README）
python3 tests/gen_stubs.py /usr/share/mingw-w64/include > "$OUT/stubs.h"
for t in "i686 32" "x86_64 64"; do
    set -- $t
    $1-w64-mingw32-g++ -std=c++17 -static -w -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -I"$OUT" \
        tests/host_test.cpp -o "$OUT/host$2.exe" -lole32 -loleaut32 -luuid -lgdi32 -ladvapi32 &
    jobs="$jobs $!"
done
for t in "i686 32" "x86_64 64"; do
    set -- $t
    $1-w64-mingw32-g++ -std=c++17 -static -w -DUNICODE -D_UNICODE tests/real_test.cpp -o "$OUT/real$2.exe" -lole32 -luuid -lgdi32
done
x86_64-w64-mingw32-g++ -static -O1 tests/list_profiles.cpp -o "$OUT/list_profiles.exe" -lole32 -luuid
for j in $jobs; do wait "$j"; done
jobs=
test -f "$OUT/host32.exe" && test -f "$OUT/host64.exe"

makensis -V2 -DTIPDIR="$OUT" installer.nsi
ls -l release
