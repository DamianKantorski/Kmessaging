#!/usr/bin/env python3
"""The static Windows build's programs may ask only for DLLs that come with
Windows. One that MSYS2's tree has (a Qt, KDE, FFmpeg, GCC runtime DLL...)
means a library was linked dynamically and the program would not start on a
clean system: exit 1 naming it.

check-imports.py --sysroot /opt/msys2/ucrt64 kmessaging.exe kmessaging-bridged.exe
"""
import argparse
import os
import re
import subprocess
import sys

OBJDUMP = os.environ.get("OBJDUMP", "x86_64-w64-mingw32-objdump")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sysroot", required=True)
    ap.add_argument("programs", nargs="+")
    a = ap.parse_args()
    theirs = {f.lower() for f in os.listdir(os.path.join(a.sysroot, "bin")) if f.lower().endswith(".dll")}
    bad = False
    for exe in a.programs:
        out = subprocess.run([OBJDUMP, "-p", exe], capture_output=True, text=True, check=True).stdout
        dlls = sorted(set(re.findall(r"DLL Name: (\S+)", out)), key=str.lower)
        foreign = [d for d in dlls if d.lower() in theirs]
        print(f"{os.path.basename(exe)}: {', '.join(dlls)}")
        if foreign:
            print(f"BŁĄD: {os.path.basename(exe)} wymaga bibliotek spoza Windows: {', '.join(foreign)}", file=sys.stderr)
            bad = True
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
