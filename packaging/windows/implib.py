#!/usr/bin/env python3
"""Import libraries made from MSYS2's own GCC runtime DLLs.

implib.py <sysroot>/bin <outdir>

The app is compiled with Arch's MinGW GCC but runs on MSYS2's libstdc++,
libgcc_s and winpthread (the ones Qt and the rest were built against). The
two libstdc++ builds do not export the same symbols: Arch's has
__cxa_thread_atexit, MSYS2's leaves it to the static start files
(libmingw32.a). Linked against Arch's import library the app asked MSYS2's
DLL for it and Windows refused to start it ("entry point not found"). With
these import libraries, found first (-L<outdir>), the app links to exactly
what MSYS2's DLLs export, and the rest comes from the start files, as in an
MSYS2 build.
"""
import os
import re
import subprocess
import sys

OBJDUMP = os.environ.get("OBJDUMP", "x86_64-w64-mingw32-objdump")
DLLTOOL = os.environ.get("DLLTOOL", "x86_64-w64-mingw32-dlltool")
# DLL -> the import library name GCC's driver links (-lstdc++, -lgcc_s, -lpthread)
RUNTIME = {
    "libstdc++-6.dll": ["libstdc++.dll.a"],
    "libgcc_s_seh-1.dll": ["libgcc_s.a"],
    "libwinpthread-1.dll": ["libwinpthread.dll.a", "libpthread.dll.a"],
}


def exports(dll):
    """the names of its [Ordinal/Name Pointer] table (the export address
    table above it has the same layout, with "Export RVA" for names)"""
    out = subprocess.run([OBJDUMP, "-p", dll], capture_output=True, text=True, check=True).stdout
    table = out.split("[Ordinal/Name Pointer] Table", 1)[1]
    return list(dict.fromkeys(
        re.findall(r"^\s*\[\s*\d+\]\s+\+base\[\s*\d+\]\s+[0-9a-f]+\s+(\S+)$", table, re.M)))


def main():
    bindir, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    for dll, libs in RUNTIME.items():
        path = os.path.join(bindir, dll)
        names = exports(path)
        deffile = os.path.join(outdir, dll + ".def")
        with open(deffile, "w") as f:
            f.write(f"LIBRARY {dll}\nEXPORTS\n")
            for n in names:
                f.write(f"    {n}\n")
        for lib in libs:
            subprocess.run([DLLTOOL, "-d", deffile, "-D", dll, "-l", os.path.join(outdir, lib)], check=True)
        print(f"implib: {dll}: {len(names)} exports")


if __name__ == "__main__":
    main()
