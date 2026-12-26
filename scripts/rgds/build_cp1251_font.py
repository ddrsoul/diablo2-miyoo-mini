#!/usr/bin/env python3
"""Append the Port Readable atlas over cp1251 (tbl_rus, dc6_rus) to src/readable_font_data.hpp. Needs Pillow."""
import struct
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[2]
data = root / "src/readable_font_data.hpp"
MARK = "// RGDS: the same font over cp1251."
font = ImageFont.truetype(str(root / "assets/readable/Forum-Regular.ttf"), 22)
height, top, n = 20, 4, 256
dc = bytearray(struct.pack("<6I", 6, 1, 0, 0, 1, n) + bytes(n * 4)); tbl = bytearray(12 + n * 14); tbl[:5] = b"Woo!\1"
for i in range(n):
    ch = bytes([i]).decode("cp1251", "replace") if i >= 32 and i != 127 else " "
    if ch == "\ufffd": ch = " "
    advance = max(1, round(font.getlength(ch))); box = font.getbbox(ch); left = min(0, box[0]); width = max(1, advance, box[2] - left)
    im = Image.new("L", (width, height)); ImageDraw.Draw(im).text((-left, -top), ch, font=font, fill=255)
    if 0 <= box[1] < top and i >= 192 or i == 168:   # the marks of capital Й and Ё are above the cell: squeeze the letter in
        full = Image.new("L", (width, height + top)); ImageDraw.Draw(full).text((-left, 0), ch, font=font, fill=255)
        base = font.getmetrics()[0]; im.paste(0, (0, 0, width, height))
        im.paste(full.crop((0, box[1], width, base)).resize((width, base - top), Image.LANCZOS), (0, 0)); im.paste(full.crop((0, base, width, height + top)), (0, base - top))
    px = im.tobytes(); rle = bytearray()
    for y in range(height - 1, -1, -1):
        row = px[y * width:(y + 1) * width]; x = 0
        while x < width:
            zero = row[x] == 0; end = x + 1
            while end < width and (row[end] == 0) == zero and end - x < 127: end += 1
            rle.append(128 + end - x if zero else end - x)
            if not zero: rle.extend(row[x:end])
            x = end
        rle.append(128)
    struct.pack_into("<I", dc, 24 + i * 4, len(dc)); dc.extend(struct.pack("<8I", 0, width, height, 0, 0, 0, 0, len(rle))); dc.extend(rle)
    at = 12 + i * 14; struct.pack_into("<H", tbl, at, i); tbl[at + 3] = advance; tbl[at + 4] = height; struct.pack_into("<H", tbl, at + 8, i)
kept = data.read_text().split(MARK)[0]
with data.open("w") as f:
    f.write(kept + MARK + "\nnamespace d2mini::readable_data {\n")
    for name, blob in (("tbl_rus", tbl), ("dc6_rus", dc)):
        f.write(f"inline constexpr std::uint8_t {name}[]={{\n")
        for at in range(0, len(blob), 32): f.write(",".join(map(str, blob[at:at + 32])) + ",\n")
        f.write("};\n")
    f.write("}\n")
