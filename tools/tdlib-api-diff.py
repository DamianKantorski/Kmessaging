#!/usr/bin/env python3
"""What changed between two versions of TDLib's API in the types and methods
the app uses (named in src/telegram).

    tools/tdlib-api-diff.py old/td_api.tl new/td_api.tl

Ends with 1 when something the app uses is gone or lost a field.
"""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src" / "telegram"


def parse(path):
    out = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        m = re.match(r"(\w+)((?: \w+:[^=]+)?) ?= (\w+);", line.strip())
        if m:
            out[m[1]] = (set(m[2].split()), m[3])
    return out


old, new = parse(sys.argv[1]), parse(sys.argv[2])
named = set()
for f in SRC.iterdir():
    named |= set(re.findall(r'"([a-z][A-Za-z0-9]+)"', f.read_text(encoding="utf-8")))
used = sorted(n for n in old if n in named)
bad = False
print(f"API: {len(old)} -> {len(new)} typów i metod, używane przez aplikację: {len(used)}")
for n in used:
    if n not in new:
        bad = True
        print(f"  USUNIĘTE  {n}")
    elif old[n] != new[n]:
        gone, more = sorted(old[n][0] - new[n][0]), sorted(new[n][0] - old[n][0])
        bad = bad or bool(gone) or old[n][1] != new[n][1]
        print(f"  {'ZMIENIONE' if gone else 'nowe pola'} {n}" + (f"  - {' '.join(gone)}" if gone else "")
              + (f"  + {' '.join(more)}" if more else ""))
kinds = sorted(n for n in new if n not in old and re.match(r"message[A-Z]|chatType|authorizationState", n))
if kinds:
    print("  nowe rodzaje: " + ", ".join(kinds))
sys.exit(bad)
