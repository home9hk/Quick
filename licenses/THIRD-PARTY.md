# 第三方資料

程式碼以 MIT 授權（見 `LICENSE`）。以下資料檔沿用各自來源的授權：

| 檔案 | 來源 | 授權 |
| --- | --- | --- |
| `data/phrases.txt` | 衍生自 [rime-essay](https://github.com/rime/rime-essay)，經篩選、統一用字並加入 `data/cantonese.txt` | LGPL-3.0（`LGPL-3.0.txt`，其引用的 GPL 見 `GPL-3.0.txt`） |
| `data/quick.txt` | ibus-table-quick-classic（Roy Chan） | 來源註明 "Freely redistributable without restriction" |
| `data/quick.txt` 的補充字 | [libcangjie](https://github.com/Cangjians/libcangjie) | 公有領域 |
| `data/simplified.txt` | 由 [OpenCC](https://github.com/BYVoid/OpenCC) 的字典篩選、合併並加入少量前文規則（`tools/build_simplified.py`） | Apache-2.0（`Apache-2.0.txt`） |
| `data/handwriting.dat`（一） | [tegaki-models](https://github.com/tegaki/tegaki) 內的 Tomoe 手寫資料，經簡化並以部件拼合部分缺字（`tools/build_strokes.py`） | LGPL-2.1（`LGPL-2.1.txt`） |
| `data/handwriting.dat`（二） | [hanzi-writer-data](https://github.com/chanind/hanzi-writer-data)／[Make Me a Hanzi](https://github.com/skishore/makemeahanzi) 的筆劃中線，衍生自文鼎字型 | Arphic Public License（`ARPHICPL.txt`） |

`data/phrases.txt` 內嵌於 `QuickTip32.dll` 與 `QuickTip64.dll`。要換成自己修改的詞表，
可取得 <https://github.com/home9hk/Quick> 的原始碼，修改該檔後執行 `./build.sh` 重新建置。
