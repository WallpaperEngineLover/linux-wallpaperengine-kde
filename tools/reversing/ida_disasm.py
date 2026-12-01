#!/usr/bin/env python3
"""Print the disassembly of an address range (idalib, private copy of the database).

    ida_disasm.py <database.i64> <lo> <hi>
"""
import os
import shutil
import sys
import tempfile


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    src = sys.argv[1]
    lo, hi = int(sys.argv[2], 16), int(sys.argv[3], 16)
    work = tempfile.mkdtemp(prefix="idadis-")
    dst = os.path.join(work, os.path.basename(src))
    shutil.copy(src, dst)
    exe = src[:-4] if src.endswith(".i64") else None
    if exe and os.path.exists(exe):
        shutil.copy(exe, os.path.join(work, os.path.basename(exe)))

    import idapro

    idapro.open_database(dst, False)
    import idc

    ea = lo
    while ea < hi:
        print("%x  %s" % (ea, idc.GetDisasm(ea)))
        ea = idc.next_head(ea, hi)
    idapro.close_database(False)
    shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
