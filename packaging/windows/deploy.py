#!/usr/bin/env python3
"""Lay out Kmessaging for Windows in one folder, what windeployqt does,
cross: the programs, the DLLs they need (followed through their imports),
Qt's and KDE's plugins, the QML modules the app imports, qt.conf, Qt's
translations and the notification file.

deploy.py --sysroot /opt/msys2/ucrt64 --exe build/bin/kmessaging.exe
          --bridged kmessaging-bridged.exe --qml qml --notifyrc packaging/kmessaging.notifyrc
          --out dist-win/Kmessaging
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

OBJDUMP = os.environ.get("OBJDUMP", "x86_64-w64-mingw32-objdump")
QMLIMPORTSCANNER = os.environ.get("QMLIMPORTSCANNER", "/usr/lib/qt6/qmlimportscanner")

# Qt plugins the app loads at run time (folders under plugins/)
PLUGIN_DIRS = [
    "platforms", "styles", "imageformats", "iconengines", "multimedia", "tls",
    "networkinformation", "generic", "kf6",
]
# QML modules loaded by name, not imported in the app's own QML: the desktop
# style (QQuickStyle "org.kde.desktop") and what it brings
EXTRA_QML = [
    "org/kde/desktop", "org/kde/qqc2desktopstyle", "org/kde/sonnet", "org/kde/kirigami",
    "QtQuick/Controls/Basic", "QtQuick/Controls/Fusion", "QtQuick/Controls/impl",
    "QtQuick/Templates", "QtQml/WorkerScript",
]
# extra programs of the sysroot: ffmpeg and ffprobe for videos and voice notes
EXTRA_EXES = ["ffmpeg.exe", "ffprobe.exe"]
# Qt's own translations, for its dialogs
LANGS = ["pl"]


def imports_of(path):
    out = subprocess.run([OBJDUMP, "-p", path], capture_output=True, text=True, check=True).stdout
    return re.findall(r"DLL Name: (\S+)", out)


def symbol_imports(path):
    """{dll: [names imported by name]}"""
    out = subprocess.run([OBJDUMP, "-p", path], capture_output=True, text=True, check=True).stdout
    res, cur = {}, None
    for line in out.splitlines():
        m = re.match(r"\s*DLL Name: (\S+)", line)
        if m:
            cur = m.group(1).lower()
            res.setdefault(cur, [])
            continue
        if cur:
            m = re.match(r"\t[0-9a-f]+\s+(?:<none>|\d+)\s+[0-9a-f]+\s+(\S+)$", line)
            if m:
                res[cur].append(m.group(1))
            elif not line.strip():
                cur = None
    return res


_exports = {}


def exports_of(path):
    if path not in _exports:
        out = subprocess.run([OBJDUMP, "-p", path], capture_output=True, text=True, check=True).stdout
        table = out.split("[Ordinal/Name Pointer] Table", 1)[-1]
        _exports[path] = set(re.findall(r"^\s*\[\s*\d+\]\s+\+base\[\s*\d+\]\s+[0-9a-f]+\s+(\S+)$", table, re.M))
    return _exports[path]


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sysroot", required=True)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--bridged", required=True)
    ap.add_argument("--qml", required=True)
    ap.add_argument("--notifyrc", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    root, out = a.sysroot, a.out
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    sysbin = os.path.join(root, "bin")
    available = {f.lower(): f for f in os.listdir(sysbin)}

    pe = []  # every program and DLL placed, to follow its imports
    for exe in (a.exe, a.bridged):
        dst = os.path.join(out, os.path.basename(exe))
        copy(exe, dst)
        pe.append(dst)
    for exe in EXTRA_EXES:
        if exe.lower() in available:
            dst = os.path.join(out, exe)
            copy(os.path.join(sysbin, exe), dst)
            pe.append(dst)

    # plugins
    plugroot = os.path.join(root, "share", "qt6", "plugins")
    for d in PLUGIN_DIRS:
        src = os.path.join(plugroot, d)
        if not os.path.isdir(src):
            continue
        for dirpath, _, files in os.walk(src):
            for f in files:
                if not f.endswith(".dll"):
                    continue
                rel = os.path.relpath(os.path.join(dirpath, f), plugroot)
                dst = os.path.join(out, "plugins", rel)
                copy(os.path.join(dirpath, f), dst)
                pe.append(dst)

    # QML modules: what the app imports (qmlimportscanner), and those above
    qmlroot = os.path.join(root, "share", "qt6", "qml")
    scan = subprocess.run([QMLIMPORTSCANNER, "-rootPath", a.qml, "-importPath", qmlroot],
                          capture_output=True, text=True, check=True).stdout
    modules = set(EXTRA_QML)
    for m in json.loads(scan):
        p = m.get("path")
        if p and p.startswith(qmlroot):
            modules.add(os.path.relpath(p, qmlroot))
    for mod in sorted(modules):
        src = os.path.join(qmlroot, mod)
        if not os.path.isdir(src):
            print(f"deploy: no QML module {mod}", file=sys.stderr)
            continue
        for dirpath, _, files in os.walk(src):
            for f in files:
                if f.endswith(".debug"):
                    continue
                s = os.path.join(dirpath, f)
                rel = os.path.relpath(s, qmlroot)
                dst = os.path.join(out, "qml", rel)
                if os.path.exists(dst):
                    continue
                copy(s, dst)
                if f.endswith(".dll"):
                    pe.append(dst)

    # libvips' HEIC loader (Session's iPhone pictures): a module it finds
    # under VIPSHOME (set to the program's folder by main.cpp) /lib
    libdir = os.path.join(root, "lib")
    for d in os.listdir(libdir):
        if d.startswith("vips-modules-"):
            src = os.path.join(libdir, d, "vips-heif.dll")
            if os.path.exists(src):
                dst = os.path.join(out, "lib", d, "vips-heif.dll")
                copy(src, dst)
                pe.append(dst)

    # the DLLs, through the imports of everything placed so far
    placed = set()
    while pe:
        f = pe.pop()
        for dll in imports_of(f):
            key = dll.lower()
            if key in placed or key not in available:
                continue  # Windows' own, or already there
            placed.add(key)
            dst = os.path.join(out, available[key])
            copy(os.path.join(sysbin, available[key]), dst)
            pe.append(dst)

    # every name the programs and DLLs import from a placed DLL must be one it
    # exports: Windows refuses to start the app otherwise ("entry point not
    # found"), which nothing at build time would tell
    missing = []
    files = [os.path.join(d, f) for d, _, fs in os.walk(out) for f in fs if f.lower().endswith((".exe", ".dll"))]
    present = {os.path.basename(f).lower(): f for f in files if os.path.dirname(f) == out}
    for f in files:
        for dll, names in symbol_imports(f).items():
            if dll in present:
                have = exports_of(present[dll])
                for n in names:
                    if n not in have:
                        missing.append(f"{os.path.relpath(f, out)}: {n} not in {dll}")
    if missing:
        print("deploy: BŁĄD: imports the DLLs do not export:", file=sys.stderr)
        for m in missing[:30]:
            print("  " + m, file=sys.stderr)
        sys.exit(1)

    # Qt's translations
    trroot = os.path.join(root, "share", "qt6", "translations")
    for lang in (LANGS if os.path.isdir(trroot) else []):
        for f in os.listdir(trroot):
            if f.endswith(f"_{lang}.qm") and f.split("_")[0] in ("qt", "qtbase", "qtdeclarative", "qtmultimedia"):
                copy(os.path.join(trroot, f), os.path.join(out, "translations", f))

    # notifications: KNotifications looks in <program folder>/data
    copy(a.notifyrc, os.path.join(out, "data", "knotifications6", os.path.basename(a.notifyrc)))

    with open(os.path.join(out, "qt.conf"), "w") as f:
        f.write("[Paths]\nPrefix=.\nPlugins=plugins\nQmlImports=qml\nTranslations=translations\n")

    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(out) for f in fs)
    print(f"deploy: {out}: {len(placed)} DLLs, {len(modules)} QML modules, {size / 1e6:.0f} MB")


if __name__ == "__main__":
    main()
