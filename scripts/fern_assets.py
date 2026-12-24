#!/usr/bin/env python3
"""Draws the launcher artwork (leaf, wordmark, button icons) into src/fern/assets/launcher.h,
and the leaf for the web pages.

Needs Pillow. Run after changing OS_WORDMARK or OS_VERSION in src/fern/Branding.h or the drawing below.
"""
import math, pathlib, re
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
from fern_art import packed_array

W, H = 552, 768
ROOT = pathlib.Path(__file__).resolve().parent.parent
ASSETS = ROOT / "src/fern/assets"
BAYER = [[0,32,8,40,2,34,10,42],[48,16,56,24,50,18,58,26],[12,44,4,36,14,46,6,38],[60,28,52,20,62,30,54,22],
         [3,35,11,43,1,33,9,41],[51,19,59,27,49,17,57,25],[15,47,7,39,13,45,5,37],[63,31,55,23,61,29,53,21]]

def leaf():
    """One wide fern leaf at about 45 degrees, blurred. 255 = darkest."""
    m = Image.new("L", (W * 2, H * 2), 0)
    d = ImageDraw.Draw(m)
    n = 60
    spine = [(10 + 1090 * i / n, 1420 - 1080 * i / n - 95 * math.sin(math.pi * i / n)) for i in range(n + 1)]
    for i in range(n):
        d.line([spine[i], spine[i + 1]], fill=255, width=int((11 * (1 - i / n) + 3) * 2))
    for i in range(7, n - 1, 3):
        t = i / n
        (x0, y0), (x1, y1) = spine[i - 1], spine[i + 1]
        h = math.hypot(x1 - x0, y1 - y0)
        tx, ty = (x1 - x0) / h, (y1 - y0) / h
        length = 430 * (math.sin(math.pi * min(1, .13 + .87 * t ** .85)) ** .75)
        for side in (-1, 1):
            nx, ny = -ty * side, tx * side
            top, bottom = [], []
            for j in range(21):
                u = j / 20
                bend = .42 + .38 * u
                x = spine[i][0] + nx * length * u + tx * length * bend * u
                y = spine[i][1] + ny * length * u + ty * length * bend * u
                w = (3 + 17 * math.sin(math.pi * min(1, .14 + .86 * u)) ** .7) * min(1, length / 230 + .25)
                top.append((x + tx * w, y + ty * w))
                bottom.append((x - tx * w, y - ty * w))
            d.polygon(top + bottom[::-1], fill=255)
    return m.resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(9))

def leaf_mark(size=150, step=6, thick=2.1):
    """The launcher's leaf as a small solid symbol: the same curve with fewer, thicker leaflets."""
    m = Image.new("L", (1200, 1600), 0)
    d = ImageDraw.Draw(m)
    n = 60
    spine = [(10 + 1090 * i / n, 1420 - 1080 * i / n - 95 * math.sin(math.pi * i / n)) for i in range(n + 1)]
    for i in range(n - 1):
        w = (12 * (1 - i / n) + 5) * 2
        d.line([spine[i], spine[i + 1]], fill=255, width=int(w))
        x, y = spine[i]
        d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=255)
    for i in range(9, 56, step):
        t = i / n
        (x0, y0), (x1, y1) = spine[i - 1], spine[i + 1]
        h = math.hypot(x1 - x0, y1 - y0)
        tx, ty = (x1 - x0) / h, (y1 - y0) / h
        length = 387 * (math.sin(math.pi * min(1, .13 + .87 * t ** .85)) ** .75)
        for side in (-1, 1):
            nx, ny = -ty * side, tx * side
            top, bottom = [], []
            for j in range(41):
                u = j / 40
                bend = .42 + .38 * u
                x = spine[i][0] + nx * length * u + tx * length * bend * u
                y = spine[i][1] + ny * length * u + ty * length * bend * u
                w = thick * (3 + 17 * math.sin(math.pi * min(1, .14 + .86 * u)) ** .7) * min(1, length / 230 + .25)
                if u > .9:
                    w *= math.sqrt(max(0, 1 - ((u - .9) / .1) ** 2))
                top.append((x + tx * w, y + ty * w))
                bottom.append((x - tx * w, y - ty * w))
            d.polygon(top + bottom[::-1], fill=255)
    m = m.crop(m.getbbox())
    k = size / max(m.size)
    return m.resize((round(m.width * k), round(m.height * k)), Image.LANCZOS).point(lambda v: 255 - v)

def leaf_path(step=6, thick=2.1, points=9):
    """The leaf_mark() drawing as one SVG path in a 512 box, for the web pages."""
    n = 60
    spine = [(10 + 1090 * i / n, 1420 - 1080 * i / n - 95 * math.sin(math.pi * i / n)) for i in range(n + 1)]
    shapes = []
    up, down = [], []
    for i in range(0, n, 6):
        (x0, y0), (x1, y1) = spine[max(0, i - 1)], spine[i + 1]
        h = math.hypot(x1 - x0, y1 - y0)
        w = 12 * (1 - i / n) + 5
        up.append((spine[i][0] - (y1 - y0) / h * w, spine[i][1] + (x1 - x0) / h * w))
        down.append((spine[i][0] + (y1 - y0) / h * w, spine[i][1] - (x1 - x0) / h * w))
    shapes.append(up + down[::-1])
    for i in range(9, 56, step):
        t = i / n
        (x0, y0), (x1, y1) = spine[i - 1], spine[i + 1]
        h = math.hypot(x1 - x0, y1 - y0)
        tx, ty = (x1 - x0) / h, (y1 - y0) / h
        length = 387 * (math.sin(math.pi * min(1, .13 + .87 * t ** .85)) ** .75)
        for side in (-1, 1):
            nx, ny = -ty * side, tx * side
            top, bottom = [], []
            for j in range(points):
                u = j / (points - 1)
                bend = .42 + .38 * u
                x = spine[i][0] + nx * length * u + tx * length * bend * u
                y = spine[i][1] + ny * length * u + ty * length * bend * u
                w = thick * (3 + 17 * math.sin(math.pi * min(1, .14 + .86 * u)) ** .7) * min(1, length / 230 + .25) * (u < 1)
                top.append((x + tx * w, y + ty * w))
                bottom.append((x - tx * w, y - ty * w))
            shapes.append((top + bottom[::-1])[::side])  # one winding, so overlaps stay filled
    xs, ys = [x for s in shapes for x, _ in s], [y for s in shapes for _, y in s]
    k = 512 / max(max(xs) - min(xs), max(ys) - min(ys))
    dx = (512 - (max(xs) - min(xs)) * k) / 2 - min(xs) * k
    dy = (512 - (max(ys) - min(ys)) * k) / 2 - min(ys) * k
    return "".join("M" + "L".join(f"{x * k + dx:.0f} {y * k + dy:.0f}" for x, y in s) + "Z" for s in shapes)

def fade():
    """Clears the leaf gradually behind the book text and at the screen's top and bottom."""
    text = Image.new("L", (W, H), 255)
    ImageDraw.Draw(text).rounded_rectangle([84, 366, 468, 474], 50, fill=0)
    text = text.filter(ImageFilter.GaussianBlur(24)).point(lambda v: int(255 * max(0, (v - 40) / 215)))
    edge = Image.new("L", (1, H))
    for y in range(H):
        edge.putpixel((0, y), int(255 * min(1, max(0, (y - 52) / 70)) * min(1, max(0, (790 - y) / 70))))
    return ImageChops.multiply(text, edge.resize((W, H)))

def sleep_fade():
    """Only the soft top and bottom edges: the lock-screen clock sits over the whole leaf."""
    edge = Image.new("L", (1, H))
    for y in range(H):
        edge.putpixel((0, y), int(255 * min(1, max(0, y / 70)) * min(1, max(0, (H + 22 - y) / 70))))
    return edge.resize((W, H))

def background_bytes(dark=.56, mask=None):
    """Panel-native 768x552, 1 = white: portrait (x, y) is panel (y, 551 - x)."""
    px = ImageChops.multiply(leaf(), mask or fade()).load()
    out = bytearray(b"\xff" * (H // 8 * W))
    for y in range(H):
        for x in range(W):
            if px[x, y] / 255 * dark > (BAYER[y % 8][x % 8] + .5) / 64:
                out[(W - 1 - x) * (H // 8) + y // 8] &= ~(0x80 >> (y & 7))
    return out

def packed(im):
    """Row-major, MSB first, 1 = ink."""
    im = im.convert("L")
    out = bytearray()
    for y in range(im.height):
        for x0 in range(0, im.width, 8):
            out.append(sum((0x80 >> b) for b in range(8) if x0 + b < im.width and im.getpixel((x0 + b, y)) < 128))
    return out

def wordmark(name, size=31):
    font = ImageFont.truetype(str(ASSETS / "Fredoka.ttf"), size)
    font.set_variation_by_axes([600, 100])
    l, t, r, b = font.getbbox(name)
    im = Image.new("L", (r - l, b - t), 255)
    ImageDraw.Draw(im).text((-l, -t), name, font=font, fill=0)
    return im

def icon(kind, size=48):
    s = 4
    im = Image.new("L", (size * s, size * s), 255)
    d = ImageDraw.Draw(im)
    c = size / 2
    p = lambda a, b: ((c + a) * s, (c + b) * s)
    if kind == "books":
        d.polygon([p(-23, -14), p(-2, -9), p(-2, 16), p(-23, 11)], fill=0)
        d.polygon([p(23, -14), p(2, -9), p(2, 16), p(23, 11)], fill=0)
    elif kind == "apps":
        for a in (-18, 3):
            for b in (-18, 3):
                d.rounded_rectangle([p(a, b), p(a + 15, b + 15)], 5 * s, fill=0)
    elif kind == "settings":
        for y, x in ((-13, 8), (0, -8), (13, 4)):
            d.line([p(-20, y), p(20, y)], fill=0, width=3 * s)
            d.ellipse([p(x - 6, y - 6), p(x + 6, y + 6)], fill=255, outline=0, width=3 * s)
    return im.resize((size, size), Image.LANCZOS)

def array(name, data):
    rows = [", ".join(f"0x{b:02x}" for b in data[i:i + 20]) for i in range(0, len(data), 20)]
    return f"inline constexpr uint8_t {name}[] = {{\n  " + ",\n  ".join(rows) + "};\n"

def main():
    branding = (ROOT / "src/fern/Branding.h").read_text()
    name, version = (re.search(rf'#define {k} "([^"]+)"', branding).group(1) for k in ("OS_WORDMARK", "OS_VERSION"))
    mark = wordmark(name)
    large = wordmark(name, 96)
    out = ["// Generated by scripts/fern_assets.py. Do not edit.\n#pragma once\n\n#include <cstdint>\n\n#include \"fern/Packed.h\"\n\n// clang-format off\n"
           "namespace fern::art {\n",
           "// Panel-native 768x552 framebuffer image, 1 = white, compressed.\n", packed_array("LEAF", background_bytes())[0],
           f"\n// Below: portrait row-major, MSB first, 1 = ink.\ninline constexpr int WORDMARK_W = {mark.width};\n"
           f"inline constexpr int WORDMARK_H = {mark.height};\n", array("WORDMARK", packed(mark)),
           "\ninline constexpr int ICON_SIZE = 48;\n"]
    out += [array("ICON_" + k.upper(), packed(icon(k))) for k in ("books", "apps", "settings")]
    out.append("}  // namespace fern::art\n// clang-format on\n")
    (ASSETS / "launcher.h").write_text("".join(out))
    (ROOT / "src/fern/NamePlateArt.h").write_text(
        "// Generated by scripts/fern_assets.py. Do not edit.\n#pragma once\n\n#include <cstdint>\n\n// clang-format off\n"
        "namespace fern::art {\n// The name on the boot and lock screens: row-major, MSB first, 1 = ink.\n"
        f"inline constexpr int WORDMARK_LARGE_W = {large.width};\ninline constexpr int WORDMARK_LARGE_H = {large.height};\n"
        + array("WORDMARK_LARGE", packed(large)) + "}  // namespace fern::art\n// clang-format on\n")
    path = leaf_path()
    web = ROOT / "src/network/html"
    (web / "shared/Leaf.html.inc").write_text(f'<svg class="leaf" viewBox="0 0 512 512" aria-hidden="true"><path d="{path}" /></svg>')
    (web / "assets/icon.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512"><rect width="512" height="512" rx="112" fill="#fff"/>'
        f'<path transform="translate(56 56) scale(.78)" d="{path}"/></svg>\n')
    logo, label = leaf_mark(), wordmark(f"{name} v{version}", 34)
    (ASSETS / "about.h").write_text(
        "// Generated by scripts/fern_assets.py. Do not edit.\n#pragma once\n\n#include <cstdint>\n#include <string_view>\n\n"
        "#include \"fern/Branding.h\"\n\n// clang-format off\nnamespace fern::art {\n"
        f"static_assert(std::string_view(OS_WORDMARK \" v\" OS_VERSION) == \"{name} v{version}\", \"run scripts/fern_assets.py\");\n"
        "// The logo and the text under it: row-major, MSB first, 1 = ink.\n"
        f"inline constexpr int LOGO_W = {logo.width};\ninline constexpr int LOGO_H = {logo.height};\n" + array("LOGO", packed(logo))
        + f"inline constexpr int VERSION_W = {label.width};\ninline constexpr int VERSION_H = {label.height};\n"
        + array("VERSION", packed(label)) + "}  // namespace fern::art\n// clang-format on\n")
    (ASSETS / "sleep_leaf.h").write_text(
        "// Generated by scripts/fern_assets.py. Do not edit.\n#pragma once\n\n#include <cstdint>\n\n#include \"fern/Packed.h\"\n\n// clang-format off\n"
        "namespace fern::art {\n// Panel-native 768x552 framebuffer image, 1 = white, compressed.\n"
        + packed_array("SLEEP_LEAF", background_bytes(.42, sleep_fade()))[0] + "}  // namespace fern::art\n// clang-format on\n")
    print("wrote", ASSETS / "launcher.h", mark.size)

if __name__ == "__main__":
    main()
