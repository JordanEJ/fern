"""Draws the 60x60 one-bit icons of the apps in apps/. Needs Pillow.

usage: make_app_icons.py <dreeve icon-512.png>
The Dreeve icon is public/assets/images/manifest/icon-512.png in Dreeve's repository.
"""

import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

APPS = Path(__file__).resolve().parent.parent / "apps"
S = 8  # drawn large, then reduced


def save(image, name):
    image = image.convert("L").resize((60, 60), Image.LANCZOS)
    image.point(lambda v: 255 if v > 140 else 0).convert("1", dither=Image.NONE).save(APPS / name / "icon.bmp")


def canvas():
    image = Image.new("L", (60 * S, 60 * S), 255)
    return image, ImageDraw.Draw(image)


def box(*values):
    return [v * S for v in values]


def weather():
    image, d = canvas()
    for i in range(8):
        a = math.radians(45 * i)
        d.line(box(38 + 15 * math.cos(a), 21 + 15 * math.sin(a), 38 + 20 * math.cos(a), 21 + 20 * math.sin(a)), 0, 3 * S)
    d.ellipse(box(28, 11, 48, 31), 255, 0, 3 * S)
    for grow, fill in ((3, 255), (0, 0), (-3.5, 255)):
        for x, y, r in ((17, 41, 11), (30, 34, 13), (43, 42, 10)):
            d.ellipse(box(x - r - grow, y - r - grow, x + r + grow, y + r + grow), fill)
        d.rectangle(box(17, 38 - max(grow, 0), 43, 52 + grow), fill)
    save(image, "weather")


def notes():
    image, d = canvas()
    d.rounded_rectangle(box(11, 5, 49, 55), 7 * S, 255, 0, 3 * S)
    for i in range(3):
        y = 18 + 12 * i
        d.line(box(18, y, 21, y + 3), 0, int(2.5 * S))
        d.line(box(21, y + 3, 26, y - 3), 0, int(2.5 * S))
        d.line(box(31, y, 42, y), 0, 3 * S)
    save(image, "notes")


def timer():
    image, d = canvas()
    d.rectangle(box(25, 3, 35, 7), 0)
    d.rectangle(box(28, 6, 32, 12), 0)
    d.ellipse(box(8, 11, 52, 55), 255, 0, 4 * S)
    d.pieslice(box(16, 19, 44, 47), -90, 30, 0)
    save(image, "timer")


weather()
notes()
timer()
if len(sys.argv) > 1:
    icon = Image.open(sys.argv[1]).convert("RGBA")
    white = Image.new("RGBA", icon.size, "white")
    save(Image.alpha_composite(white, icon), "dreeve")
