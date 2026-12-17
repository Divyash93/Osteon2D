"""Writes the small test character used to check that the runtimes draw what the editor draws.

    python tools/make_picture_rig.py

Output (runtimes/tests/picture_rig/): rig.json (Spine 4.2 JSON), images/*.png for the editor, and rig.atlas + rig.png
for the runtimes. The images are drawn here (stripes, borders, a circle) so a part that is moved, flipped, tinted
or drawn in the wrong order shows up in a picture diff. It covers regions, a weighted mesh, IK, a Bezier curve,
slot colour, attachment swaps and a draw-order change. Standard library only.
"""
import json
import os
import struct
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "runtimes", "tests", "picture_rig")


def png_bytes(w, h, px):
    raw = b"".join(b"\x00" + bytes(px[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def image(w, h, base, stripe, circle=False):
    px = [0] * (w * h * 4)
    for y in range(h):
        for x in range(w):
            if circle and (x - w / 2 + 0.5) ** 2 + (y - h / 2 + 0.5) ** 2 > (min(w, h) / 2) ** 2:
                continue  # fully transparent outside the circle
            c = base
            if (x + 2 * y) // 8 % 2 == 0:
                c = stripe
            if x < 2 or y < 2 or x >= w - 2 or y >= h - 2:
                c = (30, 30, 40)
            if x < w // 4 and y < h // 4:
                c = (250, 250, 250)  # a white corner: shows if a part is flipped or rotated
            i = (y * w + x) * 4
            px[i:i + 4] = [c[0], c[1], c[2], 255]
    return px


IMAGES = {
    "cape": (100, 160, (120, 60, 170), (150, 90, 200), False),
    "torso": (100, 140, (50, 110, 200), (80, 140, 230), False),
    "head": (80, 80, (235, 150, 60), (250, 190, 110), True),
    "eye_open": (24, 14, (240, 240, 240), (20, 20, 20), False),
    "eye_closed": (24, 14, (90, 50, 30), (60, 30, 20), False),
    "upper_arm": (90, 30, (60, 170, 90), (100, 200, 120), False),
    "lower_arm": (80, 26, (200, 190, 60), (230, 220, 100), False),
}


def cape_mesh():
    # World setup positions; bones cape1 at (0,120) and cape2 at (0,40), both pointing down (rotation -90),
    # so a world point (x, y) is (-(y - oy), x) in their local space.
    world = [(-50, 120), (50, 120), (50, 40), (50, -40), (-50, -40), (-50, 40)]  # hull order
    weights = {120: [(0, 1.0)], 40: [(0, 0.5), (1, 0.5)], -40: [(1, 1.0)]}
    origin = {0: 120, 1: 40}
    bone_index = {0: 7, 1: 8}  # cape1, cape2 in the bones list below
    verts, uvs = [], []
    for x, y in world:
        ws = weights[y]
        verts.append(len(ws))
        for b, w in ws:
            verts += [bone_index[b], -(y - origin[b]), x, w]
        uvs += [(x + 50) / 100, (120 - y) / 160]
    return {"type": "mesh", "uvs": uvs, "triangles": [0, 1, 2, 0, 2, 5, 5, 2, 3, 5, 3, 4], "vertices": verts, "hull": 6, "width": 100, "height": 160}


def rig():
    bones = [
        {"name": "root"},
        {"name": "hip", "parent": "root"},
        {"name": "torso", "parent": "hip", "rotation": 90, "length": 140},
        {"name": "head", "parent": "torso", "x": 140, "length": 80},
        {"name": "upper_arm", "parent": "torso", "x": 120, "y": -55, "rotation": -170, "length": 80},
        {"name": "lower_arm", "parent": "upper_arm", "x": 80, "rotation": 20, "length": 70},
        {"name": "hand_target", "parent": "root", "x": 95, "y": -10},
        {"name": "cape1", "parent": "root", "y": 120, "rotation": -90, "length": 80},
        {"name": "cape2", "parent": "cape1", "x": 80, "length": 80},
    ]
    slots = [
        {"name": "cape", "bone": "cape1", "attachment": "cape"},
        {"name": "upper_arm", "bone": "upper_arm", "attachment": "upper_arm"},
        {"name": "torso", "bone": "torso", "attachment": "torso"},
        {"name": "lower_arm", "bone": "lower_arm", "attachment": "lower_arm"},
        {"name": "head", "bone": "head", "attachment": "head"},
        {"name": "eye", "bone": "head", "attachment": "eye_open"},
    ]
    att = {
        "cape": {"cape": cape_mesh()},
        "upper_arm": {"upper_arm": {"x": 40, "width": 90, "height": 30}},
        "torso": {"torso": {"x": 70, "rotation": -90, "width": 100, "height": 140}},
        "lower_arm": {"lower_arm": {"x": 35, "width": 80, "height": 26}},
        "head": {"head": {"x": 40, "rotation": -90, "width": 80, "height": 80}},
        "eye": {"eye_open": {"x": 45, "y": -15, "rotation": -90, "width": 24, "height": 14},
                "eye_closed": {"x": 45, "y": -15, "rotation": -90, "width": 24, "height": 14}},
    }
    test = {
        "bones": {
            "hip": {"rotate": [{"value": 0, "curve": [0.2, 0, 0.3, 8]}, {"time": 0.5, "value": 8}, {"time": 1, "value": 0}],
                    "translate": [{"x": 0, "y": 0}, {"time": 0.5, "x": 10, "y": 5}]},
            "head": {"scale": [{"x": 1, "y": 1}, {"time": 0.5, "x": 1.15, "y": 0.9}]},
            "cape1": {"rotate": [{"value": 0}, {"time": 0.5, "value": 25}, {"time": 1, "value": -10}]},
            "cape2": {"rotate": [{"value": 0}, {"time": 0.5, "value": -30}]},
            "hand_target": {"translate": [{"x": 0, "y": 0}, {"time": 0.5, "x": -30, "y": 40}]},
        },
        "slots": {
            "torso": {"rgba": [{"color": "ffffffff"}, {"time": 0.5, "color": "ff8080ff"}]},
            "eye": {"attachment": [{"name": "eye_open"}, {"time": 0.45, "name": "eye_closed"}, {"time": 0.7, "name": "eye_open"}]},
        },
        "drawOrder": [{"time": 0.6, "offsets": [{"slot": "cape", "offset": 3}]}],
    }
    wave = {
        "bones": {
            "head": {"rotate": [{"value": 0}, {"time": 0.4, "value": -15}, {"time": 0.8, "value": 0}]},
            "hip": {"translate": [{"x": 0, "y": 0}, {"time": 0.4, "x": 0, "y": -8}, {"time": 0.8, "x": 0, "y": 0}]},
        }
    }
    return {
        "skeleton": {"hash": "osteon-picture-rig", "spine": "4.2.0", "x": 0, "y": 0, "width": 0, "height": 0, "images": "./images/"},
        "bones": bones,
        "slots": slots,
        "ik": [{"name": "arm_ik", "bones": ["upper_arm", "lower_arm"], "target": "hand_target"}],
        "skins": [{"name": "default", "attachments": att}],
        "animations": {"test": test, "wave": wave},
    }


def main():
    os.makedirs(os.path.join(ROOT, "images"), exist_ok=True)
    page_w, page_h, pad = 256, 512, 2
    page = [0] * (page_w * page_h * 4)
    atlas = ["rig.png", f"size:{page_w},{page_h}", "filter:Linear,Linear"]
    x = y = row_h = 0
    for name, (w, h, base, stripe, circle) in IMAGES.items():
        px = image(w, h, base, stripe, circle)
        with open(os.path.join(ROOT, "images", name + ".png"), "wb") as f:
            f.write(png_bytes(w, h, px))
        if x + w > page_w:
            x, y, row_h = 0, y + row_h + pad, 0
        for r in range(h):
            page[((y + r) * page_w + x) * 4:((y + r) * page_w + x + w) * 4] = px[r * w * 4:(r + 1) * w * 4]
        atlas += [name, f"bounds:{x},{y},{w},{h}"]
        x += w + pad
        row_h = max(row_h, h)
    assert y + row_h <= page_h
    with open(os.path.join(ROOT, "rig.png"), "wb") as f:
        f.write(png_bytes(page_w, page_h, page))
    with open(os.path.join(ROOT, "rig.atlas"), "w", newline="\n") as f:
        f.write("\n".join(atlas) + "\n")
    with open(os.path.join(ROOT, "rig.json"), "w", newline="\n") as f:
        json.dump(rig(), f, indent=1)
    print("wrote", os.path.normpath(ROOT))


if __name__ == "__main__":
    main()
