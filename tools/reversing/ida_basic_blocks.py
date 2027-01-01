#!/usr/bin/env python3
"""Prints the start address of every basic block of the given functions, one hex address a line.

    ida_basic_blocks.py <binary or .i64> <function ea> [...]

Feed the list to tools/wecompare/wine/compiler_trace.sh to see which blocks a run of the real compiler reaches.
Runs with plain python3 (idalib, PYTHONPATH set by the image); opens the database read only.
"""
import sys

import idapro

idapro.open_database(sys.argv[1], False)
import ida_funcs  # noqa: E402
import ida_gdl  # noqa: E402

for ea in sys.argv[2:]:
    for block in ida_gdl.FlowChart(ida_funcs.get_func(int(ea, 16))):
        print(hex(block.start_ea))
idapro.close_database(False)
