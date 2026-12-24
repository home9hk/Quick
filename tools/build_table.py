#!/usr/bin/env python3
"""產生 data/quick.txt（格式：碼<TAB>依序排列的候選字）。

用法: build_table.py quick-classic.db cangjie.db data/quick.txt

主表  ibus-table-quick-classic（Roy Chan；Freely redistributable without restriction）
      字序與傳統 Windows 速成相同，必須原樣保留，使用者的肌肉記憶才用得上。
補充  libcangjie 倉頡三代資料（公有領域），只補主表沒有的 Big5 / HKSCS 字，附加在最後。
"""
import sqlite3
import sys


def main(classic, cangjie, out):
    table = {}

    def add(code, ch):
        chars = table.setdefault(code, [])
        if ch not in chars:
            chars.append(ch)

    for code, ch in sqlite3.connect(classic).execute(
            "SELECT tabkeys, phrase FROM phrases ORDER BY tabkeys, freq DESC, id"):
        if len(ch) == 1 and code.isascii() and code.isalpha() and code.islower():
            add(code, ch)

    for code, ch in sqlite3.connect(cangjie).execute(
            "SELECT o.code, c.chchar FROM codes o JOIN chars c USING (char_index) "
            "WHERE o.version = 3 AND (c.big5 = 1 OR c.hkscs = 1) AND c.zh = 1 "
            "ORDER BY o.frequency DESC, c.char_index"):
        if code.isalpha() and code[0] not in "xz":
            add(code if len(code) == 1 else code[0] + code[-1], ch)

    with open(out, "w", encoding="utf-8", newline="\n") as f:
        for code in sorted(table):
            f.write(f"{code}\t{''.join(table[code])}\n")
    print(len(table), "codes,", sum(map(len, table.values())), "entries")


if __name__ == "__main__":
    main(*sys.argv[1:])
