#!/usr/bin/env python3
"""產生 data/simplified.txt（繁體轉簡體對照），來源為 OpenCC 的字典（Apache-2.0）。

用法: build_simplified.py OpenCC字典目錄 data/phrases.txt data/simplified.txt

每行「鍵<TAB>簡體」，依位元組排序。鍵有三種，由上而下優先：
  乾隆    送出的文字中有整個詞
  看<著   前一個字是「看」時的「著」（逐字輸入時，靠它分辨一字多譯）
  體      單字
"""
import sys

# 單獨出現時 OpenCC 偏向保留原字；逐字輸入時改用較常見的詞的寫法，例外由前一個字判斷
DEFAULTS = {"藉": "借", "瞭": "了", "彷": "仿", "牴": "抵"}
PAIRS = {p + "<藉": "藉" for p in "狼慰蘊枕藉"}
# 這些字之後的「著」是著作、顯著；其他能接「著」的字（看著、跟著）則是「着」
ZHU = set("土卓名原專編論譯顯拙遺巨合撰昭新")


def main(src, phrases, out):
    def load(name):
        rows = (l.rstrip("\n").split("\t") for l in open(f"{src}/{name}.txt", encoding="utf-8"))
        return {r[0]: r[1].split(" ") for r in rows if len(r) > 1}

    # 擴展區的類推簡化字（如 嗰→𠮶）多數字型顯示不到，寧可保留原字
    def usable(s):
        return all(ord(c) < 0x10000 for c in s)

    chars = {}
    for k, v in load("TSCharacters").items():
        good = [x for x in v if usable(x)]
        if good:
            chars[k] = good[0]
    for name in ("HKVariants", "TWVariants"):  # 衞、滙 等港台寫法
        for std, variants in load(name).items():
            for v in variants:
                if len(std) == 1 and v not in chars and std != v and std in chars:
                    chars[v] = chars[std]
    chars.update(DEFAULTS)

    table = {k: v for k, v in chars.items() if k != v}
    table.update(PAIRS)
    for line in open(phrases, encoding="utf-8"):
        head, words = line.rstrip("\n").split("\t")
        if "著" in (w[:1] for w in words.split(" ")) and head not in ZHU:
            table[head + "<著"] = "着"

    ts = {k: v[0] for k, v in load("TSPhrases").items() if usable(k + v[0]) and len(k) == len(v[0])}
    for k, v in ts.items():
        if len(k) == 2 and v[1] != chars.get(k[1], k[1]):
            table[f"{k[0]}<{k[1]}"] = v[1]

    def convert(s):
        return "".join(table.get(f"{s[i - 1] if i else ''}<{c}", table.get(c, c)) for i, c in enumerate(s))

    for k, v in ts.items():
        if 2 <= len(k) <= 4 and convert(k) != v:
            table[k] = v

    rows = sorted((k.encode(), v.encode()) for k, v in table.items())
    with open(out, "wb") as f:
        f.writelines(k + b"\t" + v + b"\n" for k, v in rows)
    print(len(rows), "列")


main(*sys.argv[1:])
