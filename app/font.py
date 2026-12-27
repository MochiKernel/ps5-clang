"""Draw the letters of app/font/ into OUT for draw.c: python3 app/font.py OUT. Needs ImageMagick (magick)."""
import concurrent.futures
import os
import struct
import subprocess
import sys

FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "font", "Montserrat-Medium.ttf")


def tables(data):
    return {data[12 + 16 * i:16 + 16 * i].decode(): struct.unpack(">II", data[20 + 16 * i:28 + 16 * i])
            for i in range(struct.unpack(">H", data[4:6])[0])}


def advances(data):
    """How far each letter from 32 to 126 moves the next one, as a share of the font's size."""
    at = {k: v[0] for k, v in tables(data).items()}
    u16 = lambda o: struct.unpack(">H", data[o:o + 2])[0]
    units, metrics = u16(at["head"] + 18), u16(at["hhea"] + 34)
    cmap = at["cmap"]
    for i in range(u16(cmap + 2)):
        sub = cmap + struct.unpack(">I", data[cmap + 8 + 8 * i:cmap + 12 + 8 * i])[0]
        if u16(sub) == 4:
            break
    n = u16(sub + 6) // 2
    end, start, delta, offset = sub + 14, sub + 16 + 2 * n, sub + 16 + 4 * n, sub + 16 + 6 * n
    out = []
    for c in range(32, 127):
        s = next(k for k in range(n) if u16(end + 2 * k) >= c)
        glyph = 0
        if u16(start + 2 * s) <= c:
            o = u16(offset + 2 * s)
            glyph = u16(offset + 2 * s + o + 2 * (c - u16(start + 2 * s))) if o else c
            glyph = (glyph + u16(delta + 2 * s)) & 65535
        out.append(u16(at["hmtx"] + 4 * min(glyph, metrics - 1)) / units)
    return out


def letter(job):
    c, size, width, height, baseline = job
    if c == " ":
        return bytes(width * height)
    text = {"\\": "\\\\", "%": "%%", "@": "\\@"}.get(c, c)
    r = subprocess.run(["magick", "-size", "%dx%d" % (width, height), "xc:black", "-font", FONT, "-pointsize", str(size), "-fill", "white",
                        "-annotate", "+4+%d" % baseline, text, "-depth", "8", "gray:-"], capture_output=True, check=True)
    assert len(r.stdout) == width * height
    return r.stdout


with open(FONT, "rb") as f:
    share = advances(f.read())
with open(sys.argv[1], "wb") as f, concurrent.futures.ThreadPoolExecutor() as pool:
    for size in (26, 36, 72):
        width, height, baseline = int(max(share) * size) + 10, int(size * 1.3) + 2, size
        f.write(struct.pack("<98i", width, height, baseline, *[round(a * size) for a in share]))
        f.write(b"".join(pool.map(letter, [(chr(c), size, width, height, baseline) for c in range(32, 127)])))
