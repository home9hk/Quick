#!/usr/bin/env python3
"""產生 data/handwriting.dat（手寫查碼用的筆劃範本，格式見 src/handwriting.cpp）。

用法: build_strokes.py tegaki-models目錄 hanzi-writer-data目錄 data/quick.txt data/handwriting.dat

來源  tegaki-models 的 Tomoe 手寫資料（LGPL-2.1）
      hanzi-writer-data／Make Me a Hanzi 的筆劃中線（Arphic Public License）
兩者都沒有的常用字和粵語字，由下面的 COMPOSED 以部件拼成。只收碼表中有的字。
"""
import glob
import html
import json
import math
import os
import re
import sys

# 部件：借用某字的第幾至幾劃，位置照舊；其餘部分佔用該字剩下的地方
PARTS = {
    "氵": "江[:3]", "亻": "他[:2]", "扌": "打[:3]", "口": "吃[:3]", "訁": "記[:7]", "釒": "針[:8]", "糹": "紅[:6]",
    "木": "村[:4]", "女": "她[:3]", "火": "燈[:4]", "土": "地[:3]", "石": "碑[:5]", "月": "腳[:4]", "衤": "初[:5]",
    "飠": "飲[:8]", "足": "跑[:7]", "目": "眼[:5]", "王": "玩[:4]", "虫": "蚊[:6]", "犭": "狗[:3]", "車": "軒[:7]",
    "馬": "騎[:10]", "疒": "病[:5]", "竹": "笑[:6]", "艹": "花[:3]", "阝": "防[:3]", "彳": "往[:3]", "日": "明[:4]",
    "禾": "秋[:5]", "門": "間[:8]", "冖": "冠[:2]", "邑": "都[-3:]", "頁": "順[-9:]", "攵": "敗[-4:]", "刂": "別[-2:]",
    "子": "孩[:3]", "米": "粉[:6]", "山": "岐[:3]", "革": "靴[:9]", "酉": "酸[:7]",
}
COMPOSED = """
佢亻巨 咁口甘 咗口左 哋口地 唞口斗 啱口岩 啲口的 喎口渦[3:] 喺口係 嗰口個 嚟口黎 搵扌溫[3:] 揾扌溫[3:] 攞扌羅 諗訁念
啩口卦 喐口郁 嘥口徙 噃口番 噉口敢 噚口尋 嚿口舊 囖口籮 孖子子 孭子貝 掹扌孟 揼扌泵 摷扌巢 擝扌盟 嗮口晒 燶火農
睺目侯 餸飠送 冧冖林 冚冖山 嗱口拿 瀡氵隨 嚤口摩 揦扌喇[3:] 搣扌滅[3:] 抌扌沈[3:] 捽扌卒 躝足蘭 踎足否 踭足爭
閪門西 𨋢車立 𨳒門小 𨳊門九 𡃁口靚 𠝹刂界 腍月念 蠄虫禽 蟧虫勞 煠火蝶[6:] 烚火合 鎅釒界 摙扌連 挼扌妥 滙氵匯 磡石勘
汙氵于 抆扌文 沘氵比 阬阝亢 佺亻全 姍女冊 姅女半 沬氵未 泜氵氐 秈禾山 芣艹不 昤日令 疢疒火 郃邑合 堉土育 崁山坎
晅日亙 栘木多 涊氵忍 訏訁于 訑訁也 軏車兀 釙釒卜 偯亻哀 偭亻面 敔攵吾 梡木完 梂木求 琍王利 紱糹拔[3:] 脰月豆 脤月辰
釭釒工 揹扌背 湩氵重 琯王官 痠疒俊[2:] 絰糹至 詖訁皮 鈐釒今 鈇釒夫 僇亻謬[7:] 塭土溫[3:] 徬彳旁 暍日喝[3:] 硿石空
綑糹困 覜目兆 詻訁各 詨訁交 跦足朱 鄗邑高 鈸釒拔[3:] 鉑釒白 鉍釒必 鈹釒皮 僎亻撰[3:] 僩亻間 嘐口謬[7:] 塽土爽
箄竹卑 蓀艹孫 裯衤周 誧訁甫 鄘邑庸 墦土番 撢扌潭[3:] 潠氵撰[3:] 箠竹垂 綞糹垂 緙糹革 緹糹是 褕衤輸[7:] 誶訁卒
踫足碰[5:] 踡足卷 輞車網[6:] 銻釒弟 頫頁兆 儐亻賓 澦氵預 澴氵環[4:] 璘王憐[3:] 璟王景 瘺疒漏[3:] 穋禾謬[7:] 篛竹弱
縑糹兼 縝糹真 縐糹芻 諼訁援[3:] 錡釒奇 嚐口嘗 嬤女麼 擭扌獲[3:] 濩氵獲[3:] 糝米參 繅糹巢 繈糹強 縿糹參 縯糹寅
鍰釒援[3:] 鍚釒陽[3:] 闋門癸 璿王睿 穠禾農 臏月賓 鎘釒隔[3:] 闐門真 儳亻讒[7:] 櫝木讀[7:] 譆訁喜 轔車憐[3:] 鏜釒堂
鏍釒累 櫬木親 騵馬原 瓖王讓[7:] 襬衤罷 鐳釒雷 玀犭羅 酈邑麗 欐木麗 瓚王贊 籣竹蘭 鑤釒暴 灤氵欒 韉革薦 讜訁黨 釅酉嚴
"""


def tomoe(path):
    text = open(path, encoding="utf-8").read()
    for body in re.findall(r"<character>(.*?)</character>", text, re.S):
        ch = html.unescape(re.search(r"<utf8>(.*?)</utf8>", body).group(1))
        yield ch, [[(int(x), int(y)) for x, y in re.findall(r'<point x="(-?\d+)" y="(-?\d+)"', s)]
                   for s in re.findall(r"<stroke>(.*?)</stroke>", body, re.S)]


def medians(folder):
    for path in sorted(glob.glob(f"{folder}/*.json")):
        ch = os.path.basename(path)[:-5]
        if len(ch) == 1:
            yield ch, [[(x, 900 - y) for x, y in s] for s in json.load(open(path, encoding="utf-8"))["medians"]]


def bounds(strokes):
    xs, ys = zip(*(p for s in strokes for p in s))
    return min(xs), min(ys), max(xs), max(ys)


def fit(strokes, box):
    l, t, r, b = bounds(strokes)
    kx, ky = (box[2] - box[0]) / max(r - l, 1), (box[3] - box[1]) / max(b - t, 1)
    return [[((x - l) * kx + box[0], (y - t) * ky + box[1]) for x, y in s] for s in strokes]


def compose(source):
    def cut(ref):
        m = re.fullmatch(r"(.)(?:\[(-?\d*):(-?\d*)\])?", ref)
        strokes = source.get(m[1])
        if not strokes:
            return None, None
        a, b, _ = slice(int(m[2]) if m[2] else None, int(m[3]) if m[3] else None).indices(len(strokes))
        return strokes[a:b], strokes[:a] + strokes[b:]

    out, failed = {}, []
    for item in COMPOSED.split():
        ch, part, rest = item[0], item[1], item[2:]
        fixed, room = cut(PARTS[part])
        body, _ = cut(rest)
        if fixed and room and body:
            out[ch] = fixed + fit(body, bounds(room))
        else:
            failed.append(item)
    if "有" in source:
        out["冇"] = source["有"][:4]
    print("拼合", len(out), "未能拼合", failed)
    return out


def simplify(p, tolerance):
    if len(p) < 3:
        return p
    (x1, y1), (x2, y2) = p[0], p[-1]
    n = math.hypot(x2 - x1, y2 - y1)
    d = [abs((x2 - x1) * (y1 - y) - (x1 - x) * (y2 - y1)) / n if n > 1e-6 else math.hypot(x - x1, y - y1) for x, y in p]
    i = max(range(len(p)), key=d.__getitem__)
    if d[i] <= tolerance:
        return [p[0], p[-1]]
    return simplify(p[:i + 1], tolerance)[:-1] + simplify(p[i:], tolerance)


def encode(ch, strokes):
    l, t, r, b = bounds(strokes)
    k = 255 / max(r - l, b - t, 1)
    out = ord(ch).to_bytes(3, "little") + bytes([len(strokes)])
    for s in strokes:
        q = simplify([((x - l) * k, (y - t) * k) for x, y in s], 6)[:255]
        out += bytes([len(q)]) + b"".join(bytes([round(x), round(y)]) for x, y in q)
    return out


def main(tegaki, hanzi, quick, out):
    table = {c for line in open(quick, encoding="utf-8") for c in line.rstrip("\n").split("\t")[1]}
    train = f"{tegaki}/data/train"
    sets = []
    for items in (medians(hanzi), tomoe(f"{train}/japanese/handwriting-ja.xml"),
                  tomoe(f"{train}/simplified-chinese/handwriting-zh_CN.xml")):
        found = {}
        for ch, strokes in items:
            strokes = [s for s in strokes if s]
            if strokes:
                found.setdefault(ch, strokes)
        sets.append(found)
    known = {}
    for s in reversed(sets):
        known.update(s)
    sets.append({c: s for c, s in compose(known).items() if c not in known})
    rows = [encode(c, s[c]) for s in sets for c in sorted(s) if c in table]
    with open(out, "wb") as f:
        f.write(b"QHW1" + b"".join(rows))
    print(len(rows), "個範本，", len(table & set().union(*sets)), "個字")


if __name__ == "__main__":
    main(*sys.argv[1:])
