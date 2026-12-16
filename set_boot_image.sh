#!/bin/bash
set -e
python3 - "$1" << 'PYEOF'
import sys, zlib, struct

def read_png_rgb(path):
    data = open(path, "rb").read()
    pos, idat = 8, bytearray()
    w = h = bd = ct = 0
    while pos < len(data):
        ln, tag = struct.unpack(">I4s", data[pos:pos+8])
        chunk = data[pos+8:pos+8+ln]
        pos += 12 + ln
        if tag == b"IHDR": w, h, bd, ct = struct.unpack(">IIBB", chunk[:10])
        elif tag == b"IDAT": idat.extend(chunk)
        elif tag == b"IEND": break
    raw = zlib.decompress(bytes(idat))
    bpp = 4 if ct == 6 else (3 if ct == 2 else 1)
    stride = w * bpp
    out = bytearray(w * h * 3)
    prev = bytearray(stride)
    rp = 0
    for y in range(h):
        flt = raw[rp]; rp += 1
        row = bytearray(raw[rp:rp+stride]); rp += stride
        if flt == 1:
            for i in range(bpp, stride): row[i] = (row[i] + row[i-bpp]) & 0xFF
        elif flt == 2:
            for i in range(stride): row[i] = (row[i] + prev[i]) & 0xFF
        elif flt == 3:
            for i in range(stride):
                a = row[i-bpp] if i >= bpp else 0
                row[i] = (row[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif flt == 4:
            for i in range(stride):
                a = row[i-bpp] if i >= bpp else 0
                b = prev[i]; c = prev[i-bpp] if i >= bpp else 0
                p = a + b - c; pa, pb, pc = abs(p-a), abs(p-b), abs(p-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        prev = row
        for x in range(w):
            dst = (y * w + x) * 3
            out[dst:dst+3] = row[x*bpp:x*bpp+3] if bpp >= 3 else bytes([row[x]]*3)
    return w, h, out

W, H = 320, 240
sw, sh, rgb = read_png_rgb(sys.argv[1])
raw_bytes = bytearray()
for y in range(H):
    sy = min(sh - 1, int(y * sh / H))
    for x in range(W):
        sx = min(sw - 1, int(x * sw / W))
        o = (sy * sw + sx) * 3
        rgb565 = ((rgb[o] & 0xF8) << 8) | ((rgb[o+1] & 0xFC) << 3) | (rgb[o+2] >> 3)
        raw_bytes += struct.pack("<H", rgb565)

open("assets/boot.raw", "wb").write(raw_bytes)
with open("include/boot_logo.h", "w") as f:
    f.write("#ifndef BOOT_LOGO_H\n#define BOOT_LOGO_H\n#include <stdint.h>\n")
    f.write("#define BOOT_RAW_W 320\n#define BOOT_RAW_H 240\n")
    f.write("static const uint16_t g_boot_raw[320 * 240] = {\n")
    vals = struct.unpack("<" + "H"*(W*H), raw_bytes)
    for i in range(0, len(vals), 20):
        f.write("    " + ",".join(f"0x{v:04X}" for v in vals[i:i+20]) + ",\n")
    f.write("};\n#endif\n")
print(f"Generated assets/boot.raw ({len(raw_bytes)//1024} KB raw RGB565)")
PYEOF
