# 速成輸入法（Windows 外掛式）

原生 Windows 程式，不需安裝任何執行環境。支援 Windows 7 至 11。

## 安裝

執行 [`release/QuickIME-Setup.exe`](release/QuickIME-Setup.exe)，不需要系統管理員權限。
不想安裝的話，直接執行 `release/QuickIME.exe` 也可以。

安裝檔沒有數位簽章，SmartScreen 可能會攔下，選「其他資訊 → 仍要執行」。
程式使用鍵盤鉤子，部分防毒軟體可能會誤報；它不連網，也不記錄按鍵。

## 使用

| 按鍵 | 作用 |
| --- | --- |
| `Ctrl`+`Space` | 切換中／英文（也可點「速／英」浮標） |
| `A`–`Y` | 輸入字根（首碼 + 尾碼） |
| `1`–`9` 或滑鼠點選 | 選字 |
| `Space` | 下一頁；只有一頁時選第一個字（可在選單改成一律選第一個字） |
| `PageUp` / `PageDown`、`-` / `=`、滾輪 | 翻頁 |
| `Backspace` / `Esc` | 刪一碼／取消 |
| `Shift`+字母、`CapsLock` | 直接輸入大寫英文 |
| `Z`+字母 | 符號 |
| `Shift`+`1`–`9` 或滑鼠點選 | 選關聯字（出字後自動顯示，可連續選；繼續打字即自動關閉） |

**選字表**：拖曳任何一邊或角落可放大縮小，字會跟著變大，並自動改排成橫式、方形或直式。
拖曳中間可移動，移動後會固定在該處。大小和位置會自動記住。

在「速／英」浮標或系統匣圖示按右鍵可開啟設定選單，包括黑暗模式、關聯字開關、自訂字庫、開機自動啟動等。

## 在遊戲中使用

- 顯示模式請選**無邊框視窗**或**視窗化**。獨佔全螢幕會蓋住所有其他視窗，選字表不會顯示；
  要突破它必須把程式碼注入遊戲，容易被反外掛系統封號，所以本程式不這樣做。
- 遊戲以系統管理員身分執行時，輸入法也要：右鍵選單 →「以系統管理員身分重新啟動」。
- 選字正常但遊戲收不到字：開啟右鍵選單的「相容送字模式」。
- 中文模式會攔截字母鍵，聊天完記得按 `Ctrl`+`Space` 切回英文再操作角色。
- 少數反外掛系統會封鎖模擬輸入，這種遊戲無法使用。

## 建置

Linux：`apt install g++ g++-mingw-w64-i686 nsis` 後執行 `./build.sh`。

碼表 `data/quick.txt` 由 `tools/build_table.py` 產生，來源為 ibus-table-quick-classic
（Roy Chan，可自由散佈）及 libcangjie（公有領域）。

關聯詞表 `data/phrases.txt` 由 `tools/build_phrases.py` 產生，衍生自
[rime-essay](https://github.com/rime/rime-essay)（LGPL-3），另加 `data/cantonese.txt` 的常用粵語詞。
