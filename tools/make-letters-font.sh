#!/usr/bin/env bash
# assets/letters-font/KmessagingLetters.ttf: the letters people dress their
# names up with (mathematical bold, script, double-struck...) and those in
# squares, for Android, whose own fonts Qt does not find them in. Out of Noto
# Sans Math and Noto Sans Symbols 2 (SIL Open Font License 1.1), under a name
# of its own.
#   tools/make-letters-font.sh [the folder with the Noto fonts]
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
FROM="${1:-/usr/share/fonts/noto}" OUT=assets/letters-font
t="$(mktemp -d)"
trap 'rm -rf "$t"' EXIT
mkdir -p "$OUT"
pyftsubset "$FROM/NotoSansMath-Regular.ttf" --unicodes=U+2100-214F,U+1D400-1D7FF --layout-features= --drop-tables+=MATH --no-hinting --output-file="$t/math.ttf"
pyftsubset "$FROM/NotoSansSymbols2-Regular.ttf" --unicodes=U+1F130-1F149,U+1F150-1F169,U+1F170-1F189 --layout-features= --no-hinting --output-file="$t/boxed.ttf"
python3 -I - "$t" "$OUT/KmessagingLetters.ttf" <<'P'
import sys
from fontTools.merge import Merger
from fontTools.ttLib import TTFont
from fontTools.ttLib.scaleUpem import scale_upem
t, out = sys.argv[1:]
parts = []
for n in ("math", "boxed"):
    f = TTFont(f"{t}/{n}.ttf")
    if not f.getBestCmap():
        continue
    if f["head"].unitsPerEm != 1000:
        scale_upem(f, 1000)
    for x in ("GSUB", "GPOS", "GDEF"):
        if x in f:
            del f[x]
    f.save(f"{t}/{n}1.ttf")
    parts.append(f"{t}/{n}1.ttf")
f = Merger().merge(parts) if len(parts) > 1 else TTFont(parts[0])
for r in list(f["name"].names):
    if r.nameID in (1, 3, 4, 16):
        r.string = "Kmessaging Letters"
    elif r.nameID == 6:
        r.string = "KmessagingLetters"
f.save(out)
print(out, len(f.getBestCmap()), "letters")
P
