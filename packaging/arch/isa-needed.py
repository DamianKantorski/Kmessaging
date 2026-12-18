#!/usr/bin/env python3
"""Set the x86 ISA level an ELF executable says it needs.

isa-needed.py LEVEL FILE...   (LEVEL: v2, v3 or v4)

The linker writes into .note.gnu.property the ISA levels its inputs were
marked with, and glibc refuses to start a program that needs more than the
CPU has ("CPU ISA level is lower than required"). On CachyOS glibc itself is
built for x86-64-v4 (or znver4/5) and its start files (crt1.o, ...) are
marked so: whatever the flags of our own code, everything linked there says
"needs v4". Our code is built with -march=x86-64-v3, so the mark is set back
to what the code really needs. build-native.sh checks the code itself for
AVX-512 instructions afterwards.
"""
import os
import struct
import sys

NT_GNU_PROPERTY_TYPE_0 = 5
GNU_PROPERTY_X86_ISA_1_NEEDED = 0xC0008002
LEVELS = {"v2": 0x3, "v3": 0x7, "v4": 0xF}  # baseline | v2 | v3 | v4


def patch(path, value):
    with open(path, "rb") as f:
        data = bytearray(f.read())
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        return False  # not 64-bit little-endian ELF
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x3A)
    changed = False
    for i in range(shnum):
        base = shoff + i * shentsize
        sh_type, = struct.unpack_from("<I", data, base + 4)
        if sh_type != 7:  # SHT_NOTE
            continue
        off, size = struct.unpack_from("<QQ", data, base + 0x18)
        pos = off
        while pos + 12 <= off + size:
            namesz, descsz, ntype = struct.unpack_from("<III", data, pos)
            name_end = pos + 12 + ((namesz + 3) & ~3)
            desc = name_end
            desc_end = desc + descsz
            if ntype == NT_GNU_PROPERTY_TYPE_0 and data[pos + 12:pos + 12 + namesz] == b"GNU\0":
                p = desc
                while p + 8 <= desc_end:
                    pr_type, pr_datasz = struct.unpack_from("<II", data, p)
                    if pr_type == GNU_PROPERTY_X86_ISA_1_NEEDED and pr_datasz == 4:
                        old, = struct.unpack_from("<I", data, p + 8)
                        if old != value:
                            struct.pack_into("<I", data, p + 8, value)
                            changed = True
                    p += 8 + ((pr_datasz + 7) & ~7)
            pos = name_end + ((descsz + 7) & ~7 if ntype == NT_GNU_PROPERTY_TYPE_0 else (descsz + 3) & ~3)
    if changed:
        # a new file put in its place, not written over: a program still
        # running from the old one ("Text file busy") keeps it
        tmp = path + ".isa-needed"
        with open(tmp, "wb") as out:
            out.write(data)
        os.chmod(tmp, os.stat(path).st_mode & 0o7777)
        os.replace(tmp, path)
    return changed


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in LEVELS:
        sys.exit(__doc__)
    for path in sys.argv[2:]:
        if patch(path, LEVELS[sys.argv[1]]):
            print(f"isa-needed: {path}: x86-64-{sys.argv[1]}")


if __name__ == "__main__":
    main()
