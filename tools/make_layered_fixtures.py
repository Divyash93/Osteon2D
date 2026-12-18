"""Writes the small layered test images in tests/data/layered (Aseprite, Krita, OpenRaster).

All three hold the same picture, 64 x 48:
  body    red 20 x 30 at (10, 8)
  arm/    a group with opacity 50%
    hand  green 8 x 6 at (40, 20)
  hidden  a hidden blue 4 x 4 at (0, 0)
Run it from the repository root: python tools/make_layered_fixtures.py
"""
import io, struct, zipfile, zlib
from PIL import Image

OUT = "tests/data/layered/"
W, H = 64, 48
RED, GREEN, BLUE = (200, 40, 40, 255), (40, 200, 40, 255), (40, 40, 200, 255)


def rect(w, h, color):
    return bytes(color) * (w * h)


# ---------------- Aseprite ----------------
def ase_string(s):
    b = s.encode()
    return struct.pack("<H", len(b)) + b


def chunk(kind, data):
    return struct.pack("<IH", len(data) + 6, kind) + data


def ase_layer(name, flags, ltype, level, opacity):
    return chunk(0x2004, struct.pack("<HHHHHHB3x", flags, ltype, level, 0, 0, 0, opacity) + ase_string(name))


def ase_cel(layer, x, y, w, h, rgba, compressed=True):
    head = struct.pack("<HhhBHh5x", layer, x, y, 255, 2 if compressed else 0, 0) + struct.pack("<HH", w, h)
    return chunk(0x2005, head + (zlib.compress(rgba, 9) if compressed else rgba))


def write_aseprite():
    chunks = [
        ase_layer("body", 1, 0, 0, 255),
        ase_layer("arm", 1, 1, 0, 128),
        ase_layer("hand", 1, 0, 1, 255),
        ase_layer("hidden", 0, 0, 0, 255),
        # cels stored out of layer order on purpose
        ase_cel(2, 40, 20, 8, 6, rect(8, 6, GREEN)),
        ase_cel(0, 10, 8, 20, 30, rect(20, 30, RED), compressed=False),
        ase_cel(3, 0, 0, 4, 4, rect(4, 4, BLUE)),
    ]
    body = b"".join(chunks)
    frame = struct.pack("<IHHH2xI", 16 + len(body), 0xF1FA, len(chunks), 100, len(chunks)) + body
    header = struct.pack("<IHHHHHIH8xB3xHBBhhHH", 128 + len(frame), 0xA5E0, 1, W, H, 32, 1, 100, 0, 0, 1, 1, 0, 0, 16, 16)
    header += b"\0" * (128 - len(header))
    open(OUT + "picture.aseprite", "wb").write(header + frame)


# ---------------- Krita ----------------
def lzf_compress(data):
    """A simple greedy LZF compressor (liblzf format)."""
    out, lit, i, table = bytearray(), bytearray(), 0, {}
    def flush():
        nonlocal lit
        while lit:
            part = lit[:32]
            out.append(len(part) - 1)
            out.extend(part)
            lit = lit[32:]
    while i < len(data):
        key = bytes(data[i:i + 3])
        ref = table.get(key) if len(key) == 3 else None
        table[key] = i
        if ref is not None and 0 < i - ref <= 8192:
            length = 3
            while i + length < len(data) and length < 264 and data[ref + length] == data[i + length]:
                length += 1
            flush()
            off = i - ref - 1
            n = length - 2
            if n < 7:
                out.append((n << 5) | (off >> 8))
            else:
                out.append((7 << 5) | (off >> 8))
                out.append(n - 7)
            out.append(off & 255)
            i += length
        else:
            lit.append(data[i])
            i += 1
    flush()
    return bytes(out)


def krita_layer(pixels_bgra_by_tile, compress):
    out = b"VERSION 2\nTILEWIDTH 64\nTILEHEIGHT 64\nPIXELSIZE 4\nDATA %d\n" % len(pixels_bgra_by_tile)
    for (tx, ty), bgra in pixels_bgra_by_tile.items():
        if compress:
            n = 64 * 64
            planar = bytes(bgra[p * 4 + c] for c in range(4) for p in range(n))
            payload = b"\x01" + lzf_compress(planar)
        else:
            payload = b"\x00" + bgra
        out += b"%d,%d,LZF,%d\n" % (tx, ty, len(payload)) + payload
    return out


def tile_with_rect(x, y, w, h, color):
    t = bytearray(64 * 64 * 4)
    r, g, b, a = color
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            t[(yy * 64 + xx) * 4:(yy * 64 + xx) * 4 + 4] = bytes((b, g, r, a))
    return bytes(t)


def write_krita():
    maindoc = f'''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE DOC PUBLIC '-//KDE//DTD krita 2.0//EN' 'http://www.calligra.org/DTD/krita-2.0.dtd'>
<DOC xmlns="http://www.calligra.org/DTD/krita" syntaxVersion="2.0" kritaVersion="5.2.0" editor="Krita">
 <IMAGE name="Unnamed" width="{W}" height="{H}" mime="application/x-kra" colorspacename="RGBA" x-res="300" y-res="300">
  <layers>
   <layer name="hidden" filename="layer4" nodetype="paintlayer" visible="0" opacity="255" x="0" y="0" colorspacename="RGBA" compositeop="normal"/>
   <layer name="vector" filename="layer5" nodetype="shapelayer" visible="1" opacity="255" x="0" y="0"/>
   <layer name="arm" filename="layer2" nodetype="grouplayer" visible="1" opacity="128" x="0" y="0" compositeop="normal">
    <layers>
     <layer name="hand" filename="layer3" nodetype="paintlayer" visible="1" opacity="255" x="32" y="0" colorspacename="RGBA" compositeop="normal">
      <masks/>
     </layer>
    </layers>
   </layer>
   <layer name="body &amp; legs" filename="layer1" nodetype="paintlayer" visible="1" opacity="255" x="0" y="0" colorspacename="RGBA" compositeop="normal"/>
  </layers>
 </IMAGE>
</DOC>
'''
    with zipfile.ZipFile(OUT + "picture.kra", "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/x-krita")
        z.writestr("maindoc.xml", maindoc, compress_type=zipfile.ZIP_DEFLATED)
        z.writestr("Unnamed/layers/layer1", krita_layer({(0, 0): tile_with_rect(10, 8, 20, 30, RED)}, True), compress_type=zipfile.ZIP_DEFLATED)
        z.writestr("Unnamed/layers/layer3", krita_layer({(0, 0): tile_with_rect(8, 20, 8, 6, GREEN)}, False), compress_type=zipfile.ZIP_DEFLATED)
        z.writestr("Unnamed/layers/layer4", krita_layer({(0, 0): tile_with_rect(0, 0, 4, 4, BLUE)}, True))


# ---------------- OpenRaster ----------------
def png_bytes(img, **kw):
    b = io.BytesIO()
    img.save(b, "PNG", **kw)
    return b.getvalue()


def write_ora():
    body = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    body.paste(Image.new("RGBA", (20, 30), RED), (10, 8))
    # The hand as a palette image with a transparent border (tRNS), the hidden layer as grey + alpha.
    hand = Image.new("P", (10, 8), 0)
    hand.putpalette([0, 0, 0, 40, 200, 40] + [0] * 762)
    hand.paste(1, (1, 1, 9, 7))
    hidden = Image.new("LA", (4, 4), (90, 255))
    stack = f'''<?xml version='1.0' encoding='UTF-8'?>
<image w="{W}" h="{H}" version="0.0.5">
 <stack>
  <layer name="hidden" src="data/hidden.png" x="0" y="0" opacity="1.0" visibility="hidden"/>
  <stack name="arm" opacity="0.502" visibility="visible">
   <layer name="hand" src="data/hand.png" x="39" y="19" opacity="1.0" visibility="visible"/>
  </stack>
  <layer name="body" src="data/body.png" x="0" y="0" opacity="1.0" visibility="visible"/>
 </stack>
</image>
'''
    with zipfile.ZipFile(OUT + "picture.ora", "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "image/openraster")
        z.writestr("stack.xml", stack, compress_type=zipfile.ZIP_DEFLATED)
        z.writestr("data/body.png", png_bytes(body, optimize=True))
        z.writestr("data/hand.png", png_bytes(hand, transparency=0))
        z.writestr("data/hidden.png", png_bytes(hidden))


write_aseprite()
write_krita()
write_ora()
print("written to", OUT)
