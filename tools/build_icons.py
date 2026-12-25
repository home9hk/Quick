#!/usr/bin/env python3
"""產生工作列圖示。用法: build_icons.py 字型檔 src （需要 Pillow）"""
import io
import struct
import sys

from PIL import Image, ImageDraw, ImageFont


def draw(font, ch, color, n):
    k = 8  # 放大繪製再縮小，邊緣才平滑
    big = Image.new("RGBA", (n * k, n * k))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle((0, 0, n * k - 1, n * k - 1), n * k // (8 if n < 32 else 6), fill=color)
    # 筆劃多的字在小圖示要盡量填滿
    size = n * k * (96 if n < 32 else 84) // 100
    f = ImageFont.truetype(font, size)
    l, t, r, b = d.textbbox((0, 0), ch, font=f)
    d.text(((n * k - l - r) / 2, (n * k - t - b) / 2), ch, font=f, fill="white")
    return big.resize((n, n), Image.LANCZOS)


def main(font, out):
    for name, ch, color in (("traditional", "繁", "#c83c1e"), ("simplified", "簡", "#1f7a4d")):
        images = []
        for n in (16, 20, 24, 32, 48, 256):
            b = io.BytesIO()
            im = draw(font, ch, color, n)
            if n == 256:
                im.save(b, "PNG")
                data = b.getvalue()
            else:  # 小尺寸用 BMP 格式，舊版 Windows 才讀得到
                px = im.transpose(Image.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
                mask = bytes(((n + 31) // 32 * 4) * n)
                data = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, len(px), 0, 0, 0, 0) + px + mask
            images.append((n, data))
        offset = 6 + 16 * len(images)
        with open(f"{out}/{name}.ico", "wb") as f:
            f.write(struct.pack("<HHH", 0, 1, len(images)))
            for n, data in images:
                f.write(struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(data), offset))
                offset += len(data)
            for _, data in images:
                f.write(data)


main(*sys.argv[1:])
