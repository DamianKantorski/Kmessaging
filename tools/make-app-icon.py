#!/usr/bin/env python3
"""The app's icon in every form it is needed in, from one drawing.

  tools/make-app-icon.py      (needs rsvg-convert and Python's Pillow)

assets/app/kmessaging.svg is the drawing (in the manner of the icon set,
tools/make-icons.py). Made from it: the stable and the dev app's icons for
Linux, each with a dot for unread messages too (packaging/, packaging/dev/),
and the Windows ones (packaging/windows/*.ico).
"""
import io, os, subprocess
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP = "io.github.damiankantorski.kmessaging"
SIZES = (16, 24, 32, 48, 64, 128, 256)

# (the letters as lines: no font needed where it is shown)
DEV = """  <rect x="27" y="43" width="34" height="17.500" rx="4.500" fill="#f67400" stroke="#fff" stroke-width="2"/>
  <path d="M33.500 47.800v8h1.900a4 4 0 0 0 0-8zM47.300 47.800h-4.600v8h4.600M42.700 51.800h4.100M50.600 47.800l2.800 8 2.800-8" fill="none" stroke="#fff" stroke-width="2.300" stroke-linecap="round" stroke-linejoin="round"/>
"""
UNREAD = '  <circle cx="51" cy="11" r="9" fill="#da4453" stroke="#fff" stroke-width="2.500"/>\n'


def put(path, svg):
    with open(os.path.join(ROOT, path), "w", encoding="utf-8") as f:
        f.write(svg)


def ico(path, svg):
    pictures = []
    for s in SIZES:
        png = subprocess.run(["rsvg-convert", "-w", str(s), "-h", str(s)], input=svg.encode(), capture_output=True, check=True)
        pictures.append(Image.open(io.BytesIO(png.stdout)).convert("RGBA"))
    pictures[-1].save(os.path.join(ROOT, path), format="ICO", sizes=[(s, s) for s in SIZES], append_images=pictures[:-1])


with open(os.path.join(ROOT, "assets", "app", "kmessaging.svg"), encoding="utf-8") as f:
    drawing = f.read()
body = drawing[:drawing.rindex("</svg>")]
for folder, name, over, windows in (("packaging", APP, "", "stable"), ("packaging/dev", APP + "-dev", DEV, "dev")):
    put(f"{folder}/{name}.svg", body + over + "</svg>\n")
    put(f"{folder}/{name}-unread.svg", body + over + UNREAD + "</svg>\n")
    ico(f"packaging/windows/kmessaging-{windows}.ico", body + over + "</svg>\n")
