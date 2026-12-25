#!/usr/bin/env python3
"""產生 data/phrases.txt（格式：字<TAB>以空白分隔的後續字詞，依詞頻排列）。

用法: build_phrases.py essay.txt cangjie.db data/cantonese.txt data/phrases.txt

essay.txt 來自 rime-essay（LGPL-3）；cangjie.db 只用來篩掉 Big5 / HKSCS 以外的字。
"""
import sqlite3
import sys

PER_HEAD = 45   # 5 頁
MIN_FREQ = 30

# essay.txt 用字與一般人打的不同：統一成右邊的寫法並合併詞頻，
# 但開頭的字兩種寫法都查得到同一份詞表。
VARIANTS = {"臺": "台", "裏": "裡", "着": "著", "爲": "為", "啓": "啟", "衆": "眾", "麪": "麵", "牀": "床"}


def main(essay, cangjie, cantonese, out):
    allowed = {r[0] for r in sqlite3.connect(cangjie).execute(
        "SELECT chchar FROM chars WHERE zh = 1 AND (big5 = 1 OR hkscs = 1)")}
    table = {}

    def add(word):
        tails = table.setdefault(word[0], [])
        if len(tails) < PER_HEAD and word[1:] not in tails:
            tails.append(word[1:])

    with open(cantonese, encoding="utf-8") as f:
        for line in f:
            if not line.startswith("#"):
                for word in line.split():
                    assert 2 <= len(word) <= 4 and all(c in allowed for c in word), word
                    add(word)

    freqs = {}
    fold = str.maketrans(VARIANTS)
    with open(essay, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) == 2 and 2 <= len(parts[0]) <= 4:
                word = parts[0].translate(fold)
                if all(c in allowed for c in word):
                    freqs[word] = freqs.get(word, 0) + float(parts[1])
    for word, freq in sorted(freqs.items(), key=lambda x: (-x[1], x[0])):
        if freq >= MIN_FREQ:
            add(word)
    for old, new in VARIANTS.items():
        if new in table:
            table[old] = table[new]

    with open(out, "w", encoding="utf-8", newline="\n") as f:
        for head in sorted(table):
            f.write(f"{head}\t{' '.join(table[head])}\n")
    print(len(table), "heads,", sum(map(len, table.values())), "phrases")


if __name__ == "__main__":
    main(*sys.argv[1:])
