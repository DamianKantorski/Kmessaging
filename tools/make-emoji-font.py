#!/usr/bin/env python3
"""The app's own emoji (assets/emoji-font/FluentEmoji.ttf), from Fluent Emoji Color.

  tools/make-emoji-font.py FluentEmojiColor.ttf        (needs fontTools, Pillow)

The font is dist/FluentEmojiColor.ttf (88 MB) of
https://github.com/tetunori/fluent-emoji-webfont (v0.8.5), made of Microsoft's
Fluent UI Emoji. It holds every emoji three times: as pictures (CBDT), as
vectors (COLR v1) and as SVG. Only the pictures stay: Qt draws them on Linux,
Windows 10 and 11, the vectors on Windows 11 only. Their colours are cut to
256 each: 9 MB, the size on the screen as it was.
"""
import io, os, sys
from concurrent.futures import ProcessPoolExecutor

from fontTools import subset
from fontTools.ttLib import TTFont
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "emoji-font", "FluentEmoji.ttf")


def smaller(png):
    im = Image.open(io.BytesIO(png)).convert("RGBA")
    im = im.quantize(256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    out = io.BytesIO()
    im.save(out, "PNG", optimize=True)
    return min(png, out.getvalue(), key=len)


def main():
    font = TTFont(sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__), recalcTimestamp=False)
    for t in ("COLR", "CPAL", "SVG "):
        del font[t]
    # the glyphs the vectors were built from go with them
    opts = subset.Options(layout_features=["*"], name_IDs=["*"], glyph_names=False, notdef_outline=True)
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=list(font.getBestCmap()))
    sub.subset(font)
    for t in ("glyf", "loca"):
        del font[t]
    strike = font["CBDT"].strikeData[0]
    names = list(strike)
    with ProcessPoolExecutor() as pool:
        for name, png in zip(names, pool.map(smaller, [strike[n].imageData for n in names], chunksize=40)):
            strike[name].imageData = png
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    font.save(OUT)
    print(f"{OUT}: {len(names)} pictures, {os.path.getsize(OUT) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
