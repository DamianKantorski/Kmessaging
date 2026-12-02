#!/usr/bin/env python3
"""Lists whatevrd's Go modules as flatpak-builder sources, for an offline build.

Build whatevrd once with an empty module cache, then point this at it:

    GOMODCACHE=/tmp/gomc go -C whatevr-<ver>/whatevrd build -tags sqlite_fts5 ./cmd/whatevrd
    packaging/flatpak/go-sources.py /tmp/gomc > packaging/flatpak/whatevrd-go-sources.json

Each .mod and .zip of the cache's download/ tree (the Go proxy's layout) becomes a
"file" source from proxy.golang.org under goproxy/ (.info files differ from the
proxy's and go does not need them for pinned versions), served to go with
GOPROXY=file://.
"""
import hashlib
import json
import pathlib
import sys

root = pathlib.Path(sys.argv[1]) / "cache" / "download"
sources = []
for f in sorted(root.rglob("*")):
    if f.suffix not in (".mod", ".zip") or "/@v/" not in f.as_posix():
        continue
    rel = f.relative_to(root).as_posix()
    sources.append({
        "type": "file",
        "url": f"https://proxy.golang.org/{rel}",
        "sha256": hashlib.sha256(f.read_bytes()).hexdigest(),
        "dest": f"goproxy/{f.parent.relative_to(root).as_posix()}",
        "dest-filename": f.name,
    })
json.dump(sources, sys.stdout, indent=2)
print()
