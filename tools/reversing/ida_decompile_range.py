#!/usr/bin/env python3
"""Decompile every function in an address range into one file with '//// <addr> <name>' headers.

    ida_decompile_range.py <database.i64> <out.c> <lo> <hi>

Same layout as the dec_all.c files of $LWE_IDA_DIR/<binary>_2842/, which classify_functions.py reads
with --dec-file. Works on a private copy of the database under idalib (headless).
"""
import os
import shutil
import sys
import tempfile


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    src, out_path = sys.argv[1], sys.argv[2]
    lo, hi = int(sys.argv[3], 16), int(sys.argv[4], 16)
    work = tempfile.mkdtemp(prefix="idadec-")
    dst = os.path.join(work, os.path.basename(src))
    shutil.copy(src, dst)
    exe = src[:-4] if src.endswith(".i64") else None
    if exe and os.path.exists(exe):
        shutil.copy(exe, os.path.join(work, os.path.basename(exe)))

    import idapro

    idapro.open_database(dst, False)
    import ida_funcs
    import ida_hexrays
    import idautils

    ida_hexrays.init_hexrays_plugin()
    done = failed = 0
    with open(out_path, "w") as out:
        for f in idautils.Functions(lo, hi):
            fn = ida_funcs.get_func(f)
            if fn is None or fn.end_ea - fn.start_ea > 60000:
                continue
            name = ida_funcs.get_func_name(f)
            try:
                out.write("//// %s %s\n%s\n" % (hex(f), name, str(ida_hexrays.decompile(f))))
                done += 1
            except Exception as e:
                out.write("//// %s %s\n// failed: %s\n" % (hex(f), name, e))
                failed += 1
    idapro.close_database(False)
    shutil.rmtree(work, ignore_errors=True)
    print("decompiled", done, "failed", failed)


if __name__ == "__main__":
    main()
