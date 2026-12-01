#!/usr/bin/env python3
"""emu.py: runs the real resourcecompiler64.exe's texture block encoder (ATI_TC_ConvertTexture, sub_1400B7450 of the 2.8.42 build) on x86
code in Unicorn, so a block encoder can be compared with the original without Wine and with its internals visible.

    python3 emu.py <resourcecompiler64.exe> <png> <dxt1|dxt3|dxt5> <out.blocks>

The pictures are RGBA 8 bit; the result is the raw compressed blocks in row order. Needs `pip install unicorn`. The executable is the
user's own copy and never ships with the project.
"""
import struct
import sys

from unicorn import (UC_ARCH_X86, UC_HOOK_CODE, UC_MODE_64, Uc, UcError)
from unicorn.x86_const import (UC_X86_REG_R8, UC_X86_REG_R9, UC_X86_REG_RAX, UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_RIP,
                               UC_X86_REG_RSP)

BASE = 0x140000000
STACK = 0x7F000000
HEAP = 0x30000000
SENTINEL = 0x7E000000
TEB = 0x7D000000
THREAD_EXIT = SENTINEL + 0x80
CRT_THREAD_START = 0x140404F3C
THREAD_STACKS = 0x80000000

ALLOC = 0x1400B62A0
FREE = 0x1400B6280
CONVERT = 0x1400B7450


class Image:
    def __init__(self, path):
        data = open(path, 'rb').read()
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        sections, optional = struct.unpack_from('<HxxxxxxxxxxxxH', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
        self.size = struct.unpack_from('<I', data, pe + 24 + 56)[0]
        self.uc = Uc(UC_ARCH_X86, UC_MODE_64)
        self.uc.mem_map(BASE, (self.size + 0xFFF) & ~0xFFF)
        self.uc.mem_write(BASE, data[:struct.unpack_from('<I', data, pe + 24 + 60)[0]])
        table = pe + 24 + optional
        for i in range(sections):
            name, vsize, va, rsize, roff = struct.unpack_from('<8sIIII', data, table + 40 * i)
            self.uc.mem_write(BASE + va, data[roff:roff + min(rsize, vsize)])
        self.uc.mem_map(STACK, 0x200000)
        self.uc.mem_map(HEAP, 0x40000000)
        self.uc.mem_map(SENTINEL, 0x10000)
        self.uc.mem_map(TEB, 0x2000)
        self.uc.mem_map(THREAD_STACKS, 0x20000000)
        self.uc.mem_write(TEB + 8, struct.pack('<QQ', STACK + 0x200000, STACK))
        self.uc.msr_write(0xC0000101, TEB)
        self.uc.mem_write(SENTINEL, b'\xc3')
        self.heap = HEAP
        self.sizes = {}
        self.threads = []
        self.current = None
        self.reason = None
        self.uc.mem_write(THREAD_EXIT, b'\xc3')
        self.uc.hook_add(UC_HOOK_CODE, self.exit_hook, begin=THREAD_EXIT, end=THREAD_EXIT)
        self.stubs = {}
        self.link_imports(data, pe)

    def link_imports(self, data, pe):
        rva, = struct.unpack_from('<I', data, pe + 24 + 112 + 8)
        table = self.read_rva(data, rva)
        stub = SENTINEL + 0x100
        entry = rva

        while True:
            original, _, _, name_rva, first = struct.unpack_from('<IIIII', self.read_rva(data, entry, 20))
            if name_rva == 0:
                break

            thunk = first
            lookup = original or first

            while True:
                value, = struct.unpack('<Q', self.read_rva(data, lookup, 8))

                if value == 0:
                    break

                name = self.read_rva(data, (value & 0x7FFFFFFF) + 2, 64).split(b'\0')[0].decode() if value >> 63 == 0 else 'ordinal'
                self.uc.mem_write(BASE + thunk, struct.pack('<Q', stub))
                self.stubs[stub] = name
                self.uc.mem_write(stub, b'\xc3')
                stub += 8
                thunk += 8
                lookup += 8

            entry += 20

        self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=SENTINEL + 0x100, end=stub)

    def read_rva(self, data, rva, count=0):
        return bytes(self.uc.mem_read(BASE + rva, count or 64))

    def hook(self, uc, address, size, user):
        name = self.stubs.get(address)

        if name is None:
            return

        rcx = uc.reg_read(UC_X86_REG_RCX)
        rdx = uc.reg_read(UC_X86_REG_RDX)
        r8 = uc.reg_read(UC_X86_REG_R8)
        result = 0

        if name == 'HeapAlloc':
            result = self.heap
            self.sizes[result] = r8
            self.heap += (r8 + 63) & ~63
        elif name == 'HeapReAlloc':
            result = self.heap
            self.heap += (r8 + 63) & ~63
            old = self.sizes.get(rdx, 0)

            if rdx and old:
                uc.mem_write(result, bytes(uc.mem_read(rdx, min(old, r8))))

            self.sizes[result] = r8
        elif name in ('HeapFree', 'GetProcessHeap', 'HeapSize'):
            result = 1 if name != 'HeapSize' else self.sizes.get(r8, 0)
        elif name in ('GetModuleHandleW', 'GetModuleHandleA'):
            result = BASE
        elif name == 'GetCurrentThreadId':
            result = 1 + (0 if self.current is None or self.current.get('main') else self.current['id'])
        elif name == 'CreateThread':
            number = len(self.threads) + 1
            top = THREAD_STACKS + number * 0x1000000 - 0x100
            self.uc.mem_write(top - 8, struct.pack('<Q', THREAD_EXIT))
            start, param = r8, uc.reg_read(UC_X86_REG_R9)

            # the CRT's thread wrapper needs the C runtime's per thread state, which this run never set up: call what it would call
            if start == CRT_THREAD_START:
                start, param = struct.unpack('<QQ', bytes(uc.mem_read(param, 16)))

            thread = {'id': number, 'start': start, 'param': param, 'rsp': top - 8 - 0x40, 'ran': False, 'done': False, 'skip': False,
                      'suspended': bool(struct.unpack('<Q', bytes(uc.mem_read(uc.reg_read(UC_X86_REG_RSP) + 8 + 32 + 8, 8)))[0] & 4)}
            self.threads.append(thread)
            result = 0x1000 + number
        elif name == 'ResumeThread':
            for thread in self.threads:
                if 0x1000 + thread['id'] == rcx:
                    thread['suspended'] = False

            result = 1
        elif name in ('Sleep', 'SleepEx', 'SwitchToThread', 'YieldProcessor', 'SleepConditionVariableSRW', 'SleepConditionVariableCS'):
            result = 1
            if self.current['skip']:
                self.current['skip'] = False
            else:
                self.current['skip'] = True
                self.reason = 'yield'
                uc.emu_stop()
                return
        elif name in ('WaitForSingleObject', 'WaitForSingleObjectEx'):
            target = next((t for t in self.threads if 0x1000 + t['id'] == rcx), None)

            if target is not None and not target['done']:
                self.reason = 'yield'
                uc.emu_stop()
                return
        elif name in ('CloseHandle', 'GetExitCodeThread'):
            result = 1
        elif name in ('GetSystemInfo', 'GetNativeSystemInfo'):
            uc.mem_write(rcx, struct.pack('<HHIQQQII', 9, 0, 4096, 0x10000, 0x7FFFFFFEFFFF, 1, 1, 8664))
        else:
            print('import', name, hex(rcx), hex(rdx), file=sys.stderr)

        uc.reg_write(UC_X86_REG_RAX, result)

    def exit_hook(self, uc, address, size, user):
        self.current['done'] = True
        self.reason = 'exit'
        uc.emu_stop()

    def put(self, data):
        address = self.heap
        self.uc.mem_write(address, bytes(data))
        self.heap += (len(data) + 63) & ~63
        return address

    def call(self, address, *args, stack_args=()):
        uc = self.uc
        rsp = STACK + 0x1F0000
        frame = list(stack_args)
        rsp -= 8 * (len(frame) + 5)
        rsp &= ~0xF
        rsp -= 8
        uc.mem_write(rsp, struct.pack('<Q', SENTINEL))
        for i, value in enumerate(frame):
            uc.mem_write(rsp + 8 + 32 + 8 * i, struct.pack('<Q', value))
        for register, value in zip((UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_R9), args):
            uc.reg_write(register, value)
        uc.reg_write(UC_X86_REG_RSP, rsp)

        main = {'main': True, 'id': 0, 'done': False, 'skip': False, 'ran': True, 'ctx': None, 'suspended': False}
        self.current = main
        rip = address

        # a cooperative scheduler: the program's own threads run when the one before them sleeps, waits or yields
        for _ in range(50000000):
            self.reason = None

            try:
                uc.emu_start(rip, SENTINEL, count=200000)
            except UcError as failure:
                raise RuntimeError('%s at rip %#x (rsp %#x), last call from %#x' % (failure, uc.reg_read(UC_X86_REG_RIP), uc.reg_read(UC_X86_REG_RSP), struct.unpack('<Q', uc.mem_read(uc.reg_read(UC_X86_REG_RSP), 8))[0]))

            if self.reason is None and uc.reg_read(UC_X86_REG_RIP) == SENTINEL:
                if self.current is main:
                    return uc.reg_read(UC_X86_REG_RAX)

                raise RuntimeError('a thread ended at the sentinel')

            if self.reason in (None, 'yield'):
                self.current['ctx'] = uc.context_save()
                self.current['rip'] = uc.reg_read(UC_X86_REG_RIP)

            candidates = [main] + [t for t in self.threads if not t['suspended']]
            candidates = [c for c in candidates if not c['done']]
            position = candidates.index(self.current) if self.current in candidates else -1
            following = candidates[(position + 1) % len(candidates)]
            self.current = following

            if not following['ran']:
                following['ran'] = True
                uc.reg_write(UC_X86_REG_RSP, following['rsp'])
                uc.reg_write(UC_X86_REG_RCX, following['param'])
                rip = following['start']
            else:
                uc.context_restore(following['ctx'])
                rip = following['rip']

        raise RuntimeError('the emulated program did not finish')


FORMATS = {'dxt1': 54, 'dxt3': 55, 'dxt5': 56, 'bc7': 53}


def compress(image, rgba, width, height, fmt, quality=0.05):
    pixels = image.put(rgba)
    out_size = {54: 8, 55: 16, 56: 16, 53: 16}[FORMATS[fmt]] * (width // 4) * (height // 4)
    out = image.put(b'\0' * out_size)
    source = bytearray(48)
    struct.pack_into('<IIIII', source, 0, 48, width, height, 4 * width, 5)
    struct.pack_into('<IQ', source, 28, len(rgba), pixels)
    dest = bytearray(48)
    struct.pack_into('<IIIII', dest, 0, 48, width, height, 0, FORMATS[fmt])
    struct.pack_into('<IQ', dest, 28, out_size, out)
    options = bytearray(1520)
    struct.pack_into('<If', options, 0, 1520, 0.0)
    struct.pack_into('<f', options, 44, quality)
    src_a, dst_a, opt_a = image.put(source), image.put(dest), image.put(options)
    try:
        result = image.call(CONVERT, src_a, dst_a, opt_a, 0)
    except RuntimeError as failure:
        # the BC7 codec's destructor ends in std::terminate here (its worker threads were never created the way the destructor expects):
        # by then every block is written
        if fmt != 'bc7' or '0x1403e2697' not in str(failure):
            raise

        result = 0

    return result, bytes(image.uc.mem_read(out, out_size))


def main():
    image = Image(sys.argv[1])
    from PIL import Image as Picture
    picture = Picture.open(sys.argv[2]).convert('RGBA')
    width, height = picture.size
    result, blocks = compress(image, picture.tobytes(), width, height, sys.argv[3])
    print('result', result)
    open(sys.argv[4], 'wb').write(blocks)


if __name__ == '__main__':
    main()
