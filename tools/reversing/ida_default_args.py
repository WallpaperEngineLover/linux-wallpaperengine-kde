#!/usr/bin/env python3
"""Arguments of the editor's "create the member when it is missing" helpers at every call site (idalib, private copy).

    ida_default_args.py <wallpaperui.exe.i64> <out.tsv> [helper=kind ...]

Default helpers (wallpaperui.exe 2.8.42): sub_1401F28A0 int (r8d), sub_1401F2990 real (xmm2, a float the decompiler drops),
sub_1401F2A90 string (r8 = address of the text), sub_1401F2C70 bool (r8b). For each call the key is the string `rdx` points
at and the value comes from the nearest preceding write of the argument register (mov / lea / movss / xorps), walking back
at most 12 instructions inside the function. Writes `caller  helper_kind  key  value` lines; `?` where no write is found.
"""
import os
import shutil
import struct
import sys
import tempfile

HELPERS = {0x1401F28A0: 'int', 0x1401F2990: 'real', 0x1401F2A90: 'string', 0x1401F2C70: 'bool'}


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    for spec in sys.argv[3:]:
        ea, kind = spec.split('=')
        HELPERS[int(ea, 16)] = kind
    work = tempfile.mkdtemp(prefix='idaargs-')
    dst = os.path.join(work, os.path.basename(src))
    shutil.copy(src, dst)
    exe = src[:-4]
    if os.path.exists(exe):
        shutil.copy(exe, os.path.join(work, os.path.basename(exe)))
    import idapro
    idapro.open_database(dst, False)
    import ida_bytes
    import ida_funcs
    import ida_ua
    import idautils
    import idc

    def text_at(ea):
        data = ida_bytes.get_strlit_contents(ea, -1, 0)
        return data.decode('latin-1') if data else None

    def operand_value(insn_ea, register):
        insn = ida_ua.insn_t()
        mnem = idc.print_insn_mnem(insn_ea)
        if mnem in ('xorps', 'xorpd', 'pxor') and idc.print_operand(insn_ea, 0) == idc.print_operand(insn_ea, 1):
            return 0.0 if register.startswith('xmm') else 0
        if mnem == 'xor' and idc.print_operand(insn_ea, 0) == idc.print_operand(insn_ea, 1):
            return 0
        ida_ua.decode_insn(insn, insn_ea)
        op = insn.ops[1]
        if op.type == ida_ua.o_imm:
            return op.value
        if op.type == ida_ua.o_mem:
            if register.startswith('xmm'):
                raw = ida_bytes.get_bytes(op.addr, 4)
                return struct.unpack('<f', raw)[0] if raw else '?'
            if mnem == 'lea':
                return text_at(op.addr)
            return '?mem'
        return '?' + idc.print_operand(insn_ea, 1)

    def find_write(call_ea, names, start):
        ea = call_ea
        for _ in range(12):
            ea = idc.prev_head(ea, start)
            if ea == idc.BADADDR or ea < start:
                return None
            if idc.print_operand(ea, 0) in names and idc.print_insn_mnem(ea) in ('mov', 'lea', 'movss', 'movsd', 'xorps', 'xor', 'movaps', 'movd'):
                return ea
        return None

    with open(out, 'w') as f:
        for helper, kind in HELPERS.items():
            for xref in idautils.CodeRefsTo(helper, False):
                func = ida_funcs.get_func(xref)
                if not func:
                    continue
                key_ea = find_write(xref, ('rdx', 'edx'), func.start_ea)
                key = operand_value(key_ea, 'rdx') if key_ea else '?'
                register = {'real': ('xmm2',), 'string': ('r8',), 'int': ('r8d', 'r8'), 'bool': ('r8b', 'r8d', 'r8')}.get(kind, ('r8',))
                value_ea = find_write(xref, register, func.start_ea)
                value = operand_value(value_ea, register[0]) if value_ea else '?'
                f.write('%x\t%s\t%s\t%s\n' % (func.start_ea, kind, key, value))
    idapro.close_database(False)
    shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
