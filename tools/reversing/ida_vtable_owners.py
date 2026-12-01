#!/usr/bin/env python3
"""Which vtable (RTTI class name) or data table holds a function: the way to place functions that no code calls.

    ida_vtable_owners.py <database.i64> <functions.tsv> <out.json> [status]

For every function of the table whose status column is `status` (default open?) and whose class starts with app,
looks at its data references. A reference inside a vtable gives the MSVC RTTI class name (the complete object
locator sits in the slot before the first one), slot index and slot count; a function whose code takes the address (lea, mov offset: a callback handed to someone) is reported as taken_by; any other data reference is reported
without a vtable shape just the address and segment. Runs under idalib on a private copy, like ida_function_features.py.
"""
import csv
import json
import os
import shutil
import sys
import tempfile


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    src, tsv, out = sys.argv[1:4]
    status = sys.argv[4] if len(sys.argv) > 4 else 'open?'
    work = tempfile.mkdtemp(prefix='idavt-')
    dst = os.path.join(work, os.path.basename(src))
    shutil.copy(src, dst)
    exe = src[:-4]
    if os.path.exists(exe):
        shutil.copy(exe, os.path.join(work, os.path.basename(exe)))
    import idapro
    idapro.open_database(dst, False)
    import ida_bytes
    import ida_funcs
    import ida_segment
    import ida_xref
    import idautils
    import idc

    base = idc.get_first_seg()
    image = ida_segment.get_first_seg().start_ea
    for s in idautils.Segments():
        image = min(image, s)

    def rtti_name(col):
        if col < image or ida_bytes.get_dword(col) not in (0, 1):
            return None
        if ida_bytes.get_dword(col) != 1:
            return None
        td = image + ida_bytes.get_dword(col + 12)
        raw = idc.get_strlit_contents(td + 16, -1, 0)
        if not raw:
            return None
        s = raw.decode('latin1')
        return s if s.startswith('.?A') else None

    def table_of(ref):
        a = ref & ~7
        if not ida_funcs.get_func(ida_bytes.get_qword(a)):
            return None
        while ida_funcs.get_func(ida_bytes.get_qword(a - 8)):
            a -= 8
        n = 0
        while ida_funcs.get_func(ida_bytes.get_qword(a + 8 * n)):
            n += 1
        name = rtti_name(ida_bytes.get_qword(a - 8)) if ida_bytes.get_qword(a - 8) else None
        users = sorted({ida_funcs.get_func(x.frm).start_ea for x in idautils.XrefsTo(a) if ida_funcs.get_func(x.frm)})
        return a, n, name, users

    wanted = []
    for r in csv.DictReader(open(tsv), delimiter='\t'):
        if r['status'] == status and r['class'].startswith('app'):
            wanted.append(int(r['ea'], 16))
    res = {}
    for ea in wanted:
        items = []
        for x in idautils.XrefsTo(ea):
            fn = ida_funcs.get_func(x.frm)
            if fn:
                if x.type in (ida_xref.dr_O, ida_xref.dr_R, ida_xref.dr_W) and fn.start_ea != ea:
                    items.append({'taken_by': '%x' % fn.start_ea, 'at': hex(x.frm)})
                continue
            seg = ida_segment.getseg(x.frm)
            if seg is None or ida_segment.get_segm_name(seg) in ('.pdata', '.xdata'):
                continue
            t = table_of(x.frm)
            if t:
                items.append({'table': '%x' % t[0], 'slot': (x.frm - t[0]) // 8, 'slots': t[1], 'rtti': t[2],
                              'users': ['%x' % u for u in t[3][:6]]})
            else:
                items.append({'data': hex(x.frm), 'seg': ida_segment.get_segm_name(seg)})
        if items:
            res['%x' % ea] = items
    json.dump(res, open(out, 'w'), indent=0)
    print(len(wanted), 'functions,', len(res), 'with data references')
    idapro.close_database()


main()
