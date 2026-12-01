#!/usr/bin/env python3
"""Dump per function facts of an IDA database as JSON lines, input of classify_functions.py.

    ida_function_features.py <database.i64 or binary> <out.jsonl>

Runs under idalib (IDADIR and PYTHONPATH as in the container, headless only) on a private copy of
the database, so the cached analysis is never written to. One line per function:

    ea, end, size, name, auto (name is sub_xxx), lib/thunk flags, blocks, insns,
    callers (count of distinct calling functions), callees (internal function addresses),
    imports (imported names it reaches), strings (up to 8 referenced strings, cut to 80 chars),
    vtable (it loads the address of a data item named like a vtable / RTTI),
    globals (distinct .data/.bss items it references), rdata (distinct .rdata items it references)
"""
import json
import os
import shutil
import sys
import tempfile


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out_path = sys.argv[1], sys.argv[2]

    work = tempfile.mkdtemp(prefix="idafeat-")
    base = os.path.basename(src)
    dst = os.path.join(work, base)
    shutil.copy(src, dst)
    exe = src[:-4] if src.endswith(".i64") else None
    if exe and os.path.exists(exe):
        shutil.copy(exe, os.path.join(work, os.path.basename(exe)))

    import idapro

    idapro.open_database(dst, not src.endswith(".i64"))

    import ida_funcs
    import ida_nalt
    import ida_segment
    import idautils
    import idc

    sc = idautils.Strings()
    sc.setup(strtypes=[ida_nalt.STRTYPE_C, ida_nalt.STRTYPE_C_16], minlen=4)
    strings = {}
    for s in sc:
        strings[s.ea] = str(s)

    imports = {}

    def collect(ea, name, ordinal):
        if name:
            imports[ea] = name
        return True

    for i in range(ida_nalt.get_import_module_qty()):
        ida_nalt.enum_import_names(i, collect)

    rows = []
    callers = {}
    starts = [f for f in idautils.Functions()]
    for f in starts:
        fn = ida_funcs.get_func(f)
        if fn is None:
            continue
        callees = set()
        imps = set()
        strs = []
        insns = 0
        vt = False
        glob = set()
        rd = set()
        for h in idautils.FuncItems(f):
            insns += 1
            for x in idautils.CodeRefsFrom(h, False):
                g = ida_funcs.get_func(x)
                if g is not None and g.start_ea != f:
                    callees.add(g.start_ea)
                    callers.setdefault(g.start_ea, set()).add(f)
            for d in idautils.DataRefsFrom(h):
                if d in strings:
                    if len(strs) < 8 and strings[d] not in strs:
                        strs.append(strings[d][:80])
                elif d in imports:
                    imps.add(imports[d])
                else:
                    nm = idc.get_name(d)
                    if nm and ("vftable" in nm or nm.startswith("??_7") or nm.startswith("off_")):
                        vt = True
                    ds = ida_segment.getseg(d)
                    if ds is not None:
                        dn = ida_segment.get_segm_name(ds)
                        if dn == ".data":
                            glob.add(d)
                        elif dn == ".rdata":
                            rd.add(d)
        blocks = 0
        try:
            blocks = sum(1 for _ in idautils.FlowChart(fn))
        except Exception:
            pass
        name = idc.get_func_name(f)
        seg = ida_segment.getseg(f)
        rows.append(
            {
                "ea": f,
                "end": fn.end_ea,
                "size": fn.end_ea - f,
                "name": name,
                "auto": name.startswith("sub_"),
                "lib": bool(fn.flags & ida_funcs.FUNC_LIB),
                "thunk": bool(fn.flags & ida_funcs.FUNC_THUNK),
                "seg": ida_segment.get_segm_name(seg) if seg else "",
                "blocks": blocks,
                "insns": insns,
                "callees": sorted(callees),
                "imports": sorted(imps),
                "strings": strs,
                "vtable": vt,
                "globals": len(glob),
                "rdata": len(rd),
            }
        )
    with open(out_path, "w") as out:
        for r in rows:
            r["callers"] = len(callers.get(r["ea"], ()))
            out.write(json.dumps(r) + "\n")

    idapro.close_database(False)
    shutil.rmtree(work, ignore_errors=True)
    print("functions", len(rows), "strings", len(strings), "imports", len(imports))


if __name__ == "__main__":
    main()
