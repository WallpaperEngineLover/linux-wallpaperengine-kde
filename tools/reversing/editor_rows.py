#!/usr/bin/env python3
"""Runs parts of wallpaperui.dll (WE 2.9.50) in unicorn with the helpers replaced.

    editor_rows.py <wallpaperui.dll> --defaults <ea> [ea ...]     what "fill in what is missing" functions write into an empty element
                                                                  (particle elements: 1801CD5E0 .. 1801D7B90)
    editor_rows.py <wallpaperui.dll> --trace <section>/<name>     helper calls of the particle panel; fails for most elements, take
                                                                  panel_rows.py for the rows
"""
import struct
import sys

import unicorn
from unicorn import x86_const as x

PANEL = 0x18025D6F0
COMPARE, FIND, MEMBER, MALLOC = 0x1800470F0, 0x180316F20, 0x180316BD0, 0x180DA71C0
DEFAULTS = range(0x1801CA000, 0x1801D8000)
SUB_PANELS = range(0x180259000, 0x18025E000)
HEAP, STACK, ZERO = 0x10000000, 0x20000000, 0x30000000


class Machine:
    def __init__(self, path):
        data = open(path, 'rb').read()
        pe = struct.unpack_from('<I', data, 60)[0]
        count, optional = struct.unpack_from('<H', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
        base, size = struct.unpack_from('<Q', data, pe + 48)[0], struct.unpack_from('<I', data, pe + 24 + 56)[0]
        self.uc = unicorn.Uc(unicorn.UC_ARCH_X86, unicorn.UC_MODE_64)
        self.uc.mem_map(base, (size + 0xFFFF) & ~0xFFFF)
        for i in range(count):
            _, va, raw, offset = struct.unpack_from('<IIII', data, pe + 24 + optional + 40 * i + 8)
            self.uc.mem_write(base + va, data[offset:offset + raw])
        for area in (HEAP, STACK, ZERO):
            self.uc.mem_map(area, 0x400000)
        self.uc.mem_map(0, 0x10000)
        self.base, self.image = base, size
        self.uc.hook_add(unicorn.UC_HOOK_BLOCK, self.block)
        self.pristine = self.uc.context_save()

    def reg(self, name):
        return self.uc.reg_read(getattr(x, 'UC_X86_REG_' + name))

    def text(self, address):
        try:
            raw = bytes(self.uc.mem_read(address, 400)).split(b'\0')[0].decode('ascii')
            return raw if all(' ' <= c <= '~' for c in raw) else None
        except (unicorn.UcError, UnicodeDecodeError):
            return None

    def alloc(self, size):
        at = self.heap
        self.heap += (size + 31) & ~15
        self.uc.mem_write(at, b'\0' * size)
        return at

    def leave(self, value):
        rsp = self.reg('RSP')
        self.uc.reg_write(x.UC_X86_REG_RIP, struct.unpack('<Q', self.uc.mem_read(rsp, 8))[0])
        self.uc.reg_write(x.UC_X86_REG_RSP, rsp + 8)
        self.uc.reg_write(x.UC_X86_REG_RAX, value)

    def block(self, uc, address, size, _):
        if address == 0x1000:
            uc.emu_stop()
        elif address in self.entries and address != self.start:
            value = self.call(address)
            if value is not None:
                self.leave(value)

    def run(self, start, args, call, entries):
        self.start, self.call, self.entries, self.heap = start, call, entries, HEAP
        self.uc.context_restore(self.pristine)
        rsp = STACK + 0x300000 - 8
        self.uc.mem_write(STACK + 0x200000, b'\0' * 0x110000)
        self.uc.mem_write(ZERO + 0x1000, b'\0' * 0x10000)
        self.uc.mem_write(rsp, struct.pack('<Q', 0x1000))
        self.uc.reg_write(x.UC_X86_REG_RSP, rsp)
        for name, value in zip(('RCX', 'RDX', 'R8', 'R9'), args):
            self.uc.reg_write(getattr(x, 'UC_X86_REG_' + name), value)
        self.uc.emu_start(start, 0x1000, count=3000000)


def function_starts(path):
    """RUNTIME_FUNCTION starts of .pdata: the block hook only acts on these"""
    data = open(path, 'rb').read()
    pe = struct.unpack_from('<I', data, 60)[0]
    rva, size = struct.unpack_from('<II', data, pe + 24 + 112 + 3 * 8)
    count, optional = struct.unpack_from('<H', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
    for i in range(count):
        _, va, raw, offset = struct.unpack_from('<IIII', data, pe + 24 + optional + 40 * i + 8)
        if va <= rva < va + raw:
            at = offset + rva - va
            return {COMPARE, FIND, MEMBER, MALLOC} | {0x180000000 + struct.unpack_from('<I', data, at + 12 * k)[0] for k in range(size // 12)}
    return set()


def defaults(machine, address, starts):
    """what one fill-in-what-is-missing function writes into an empty element"""
    slots = {}

    def call(at):
        if at == FIND:
            return 1 if machine.text(machine.reg('RDX')) in slots else 0
        if at == MEMBER:
            key = machine.text(machine.reg('RDX'))
            if key not in slots:
                slots[key] = machine.alloc(40)
            return slots[key]
        if at == MALLOC:
            return machine.alloc(machine.reg('RCX') & 0xFFFF)
        if at in (0x180316B00, 0x180079580, 0x1807D4950):
            return 0
        return None

    machine.run(address, [machine_root(machine)], call, starts)
    result = {}
    for key, slot in slots.items():
        raw = bytes(machine.uc.mem_read(slot, 16))
        kind = raw[8]
        if kind == 3:
            result[key] = struct.unpack_from('<d', raw)[0]
        elif kind in (1, 2):
            result[key] = struct.unpack_from('<q', raw)[0]
        elif kind == 4:
            at = struct.unpack_from('<Q', raw)[0]
            result[key] = machine.text(at + 4 if raw[9] & 1 else at)
        elif kind == 5:
            result[key] = bool(raw[0])
        else:
            result[key] = None
    return result


def machine_root(machine):
    return ZERO + 0x1000


def trace(machine, section, name, starts):
    calls = []
    section_at, name_at, key_at = ZERO + 0x100, ZERO + 0x200, ZERO + 0x300
    for at, value in ((section_at, section), (name_at, name), (key_at, section)):
        machine.uc.mem_write(at, struct.pack('<Q', at + 0x40) + b'\0' * 8 + struct.pack('<QQ', len(value), 31) + b'\0' * 0x20
                             + value.encode() + b'\0')

    def call(at):
        if at in SUB_PANELS:
            calls.append((at, 'enter'))
            return None
        args = [machine.reg(r) for r in ('RCX', 'RDX', 'R8', 'R9')]
        rsp = machine.reg('RSP')
        stack = [struct.unpack('<Q', machine.uc.mem_read(rsp + 40 + 8 * i, 8))[0] for i in range(4)]
        shown = [machine.text(a) or a for a in args + stack]
        floats = [struct.unpack('<f', struct.pack('<I', machine.reg('XMM%d' % i) & 0xFFFFFFFF))[0] for i in range(4)]
        calls.append((at, shown, floats))
        if at == COMPARE:
            return int(machine.text(args[1]) in (section, name))
        if at == MALLOC:
            return machine.alloc(args[0] & 0xFFFF)
        return machine.alloc(256)

    machine.run(PANEL, [ZERO + 0x1000, section_at, ZERO + 0x2000, section_at], call, starts)
    return calls


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    starts = function_starts(sys.argv[1])
    machine = Machine(sys.argv[1])
    if sys.argv[2:3] == ['--trace']:
        for entry in trace(machine, *sys.argv[3].split('/'), starts):
            print('%x' % entry[0], *entry[1:])
    elif sys.argv[2:3] == ['--defaults']:
        for ea in sys.argv[3:]:
            print(ea, defaults(machine, int(ea, 16), starts))
    else:
        sys.exit(__doc__)
