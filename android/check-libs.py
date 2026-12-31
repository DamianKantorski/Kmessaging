#!/usr/bin/env python3
"""A package's libraries: each one that another needs, or that Qt loads at the
start (libs.xml), is there or Android's own. For what build.gradle.in leaves out.

  android/check-libs.py <file.apk> <libs.xml> <llvm-readelf>"""
import os, re, subprocess, sys, tempfile, zipfile

SYSTEM = {f"lib{n}.so" for n in ("c", "m", "dl", "z", "log", "android", "EGL", "GLESv2", "GLESv3", "OpenSLES", "aaudio", "mediandk",
                                 "jnigraphics", "camera2ndk", "vulkan", "nativewindow")}
apk, xml, readelf = sys.argv[1:]
with zipfile.ZipFile(apk) as z, tempfile.TemporaryDirectory() as t:
    libs = [n for n in z.namelist() if n.startswith("lib/") and n.endswith(".so")]
    have = {os.path.basename(n) for n in libs}
    packed = [n for n in libs if z.getinfo(n).compress_type != zipfile.ZIP_STORED]
    bad = [f"compressed: {n}" for n in packed]
    for n in libs:
        out = subprocess.run([readelf, "-d", z.extract(n, t)], capture_output=True, text=True, check=True).stdout
        bad += [f"{os.path.basename(n)} needs {x}" for x in re.findall(r"NEEDED.*\[(.*?)\]", out) if x not in have | SYSTEM]
for item in re.findall(r"<item>[^;<]+;([^<]*)</item>", open(xml).read()):
    for x in filter(None, item.split(":")):
        name = x if x.endswith(".so") else f"lib{x}.so"
        if name not in have:
            bad.append(f"libs.xml has {name}")
if bad:
    sys.exit("the package is not whole:\n  " + "\n  ".join(bad))
print(f"{len(libs)} libraries, whole")
