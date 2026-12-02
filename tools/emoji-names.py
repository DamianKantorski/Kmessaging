#!/usr/bin/env python3
"""Put English names into assets/emoji.json from emojibase-data (MIT).

    npm pack emojibase-data && tar xzf emojibase-data-*.tgz
    tools/emoji-names.py package/en/data.json

"n" becomes the English label; the Polish one moves to "p" (kept if present).
"""
import json
import sys

def norm(s):
    return s.replace("️", "")

labels = {}
for e in json.load(open(sys.argv[1])):
    labels[norm(e["emoji"])] = e["label"]
    for s in e.get("skins") or []:
        labels.setdefault(norm(s["emoji"]), s["label"])

path = "assets/emoji.json"
data = json.load(open(path))
for e in data["emoji"]:
    if "p" not in e:
        e["p"] = e["n"]
    e["n"] = labels.get(norm(e["e"]), e["p"])
json.dump(data, open(path, "w"), ensure_ascii=False, separators=(",", ":"))
print(f"{len(data['emoji'])} emoji")
