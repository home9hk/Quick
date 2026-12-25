# 速成輸入法

Windows 的正式輸入法（TSF 文字服務），與「Microsoft 速成」同類：由 Windows 直接交付按鍵，
沒有常駐程式、鍵盤鉤子或模擬輸入，也不連網。支援 Windows 7 至 11。

## 安裝

1. 執行 [`release/QuickIME-Setup.exe`](release/QuickIME-Setup.exe)，需要系統管理員權限。舊版會自動移除。
2. 登出再登入 Windows（讓所有程式載入新版）。
3. 按 `Win`+`空白鍵`，選「速成輸入法」，在「繁體中文（香港）」或「繁體中文（台灣）」底下。

清單沒有出現時，到「設定 → 時間與語言 → 語言與地區 → 繁體中文 → 語言選項 → 新增鍵盤」加入。

安裝檔沒有數位簽章，SmartScreen 或防毒軟體仍可能攔下。

## 使用

| 按鍵 | 作用 |
| --- | --- |
| `Win`+`Space` | 選用／離開本輸入法 |
| 按一下 `Shift` | 切換中／英文（也可點工作列上的「繁／簡／英」） |
| `Ctrl`+`` ` `` | 切換輸出繁體／簡體字 |
| `Alt`+`` ` `` | 開啟／關閉手寫查碼方框（`Esc` 關閉） |
| `A`–`Y` | 輸入字根（首碼 + 尾碼） |
| `1`–`9` 或滑鼠點選 | 選字 |
| `Shift`+`1`–`9` 或滑鼠點選 | 選關聯字（出字後自動顯示，可連續選；繼續打字即自動關閉） |
| `Space` | 下一頁；只有一頁時選第一個字（可改成一律選第一個字） |
| `PageUp` / `PageDown`、`-` / `=`、滾輪 | 翻頁 |
| `Backspace` / `Esc` | 刪一碼／取消 |
| `Shift`+字母 | 直接輸入英文（`CapsLock` 不影響中文輸入） |
| `Z`+字母 | 符號 |

- **選字表**跟着正在輸入的文字移動，並且不遮住文字：平常在下方，不夠位置就改到上方或旁邊。
- **大小**：用滑鼠拖曳任何一邊或角落，字會跟着變大變小，大小會自動記住。
- **設定**：在選字表或工作列的「繁／簡／英」按右鍵，可選輸出繁體／簡體、雙直排／單直排、黑暗模式、關聯字、全形標點等。
- **手寫查碼**：忘記某個字的碼時，在方框內用滑鼠寫出來，右邊會列出相似的字和速成頭尾碼。
  辨識完全在本機進行；約支援 8,500 字，不用理會筆順。
- **輸出簡體字**：預設輸出繁體。切換後照樣用繁體選字，送出時才轉成簡體；設定會記住。
- **自訂字庫**：開始功能表 →「速成輸入法 自訂字庫」。

## 在遊戲中使用

- 遊戲必須支援 Windows 輸入法；用不了 Microsoft 速成的遊戲，這個也用不了。
- 請用**無邊框視窗**或**視窗化**。獨佔全螢幕下，只有會自行繪製候選字的遊戲才看得到候選字。
- 遊戲沒有回報文字位置時，選字表會顯示在畫面中下方；拖到別處後會記住位置。
- 不打字時按一下 `Shift` 切到英文，以免影響操作。嫌 `Shift` 礙事，可在設定中關閉。
- 嚴格的反外掛系統可能會封鎖沒有數位簽章的輸入法。

## 建置與測試

Linux：`apt install g++ g++-mingw-w64-i686 g++-mingw-w64-x86-64 nsis` 後執行 `./build.sh`（包含引擎測試）。

`tests/host_test.cpp` 扮演應用程式端的 TSF，載入真正的 DLL 打字並檢查結果，可在 Windows 或 Wine 執行：
`wine build/host64.exe build/QuickTip64.dll`

每次推送，GitHub Actions 都會由原始碼重新建置，再在 Windows 上執行端對端測試、安裝測試，
以及以真實按鍵在標準文字框打字的測試（`tests/real_test.cpp`）。
安裝檔可在該次執行的 Artifacts 下載；推送 `v4.0.2` 這類標籤則會自動發佈到 Releases。

## 授權

程式碼採用 [MIT 授權](LICENSE)。內附的碼表和關聯詞表沿用來源的授權，
其中 `data/phrases.txt` 為 LGPL-3.0、`data/simplified.txt` 為 Apache-2.0、
`data/handwriting.dat` 為 LGPL-2.1 及 Arphic Public License，詳見 [第三方資料](licenses/THIRD-PARTY.md)。

碼表 `data/quick.txt` 由 `tools/build_table.py` 產生，來源為 ibus-table-quick-classic
（Roy Chan，可自由散佈）及 libcangjie（公有領域）。

手寫範本 `data/handwriting.dat` 由 `tools/build_strokes.py` 產生，衍生自 Tegaki／Tomoe（LGPL-2.1）及
Make Me a Hanzi（Arphic Public License）。

繁簡對照 `data/simplified.txt` 由 `tools/build_simplified.py` 產生，衍生自 [OpenCC](https://github.com/BYVoid/OpenCC)（Apache-2.0）。

關聯詞表 `data/phrases.txt` 由 `tools/build_phrases.py` 產生，衍生自
[rime-essay](https://github.com/rime/rime-essay)（LGPL-3），另加 `data/cantonese.txt` 的常用粵語詞。
