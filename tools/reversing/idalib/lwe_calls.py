import sys

import idapro

idapro.open_database('wallpaper64.exe', False)
import ida_funcs  # noqa: E402
import idc  # noqa: E402

function = ida_funcs.get_func(int(sys.argv[1], 16))
lines = []
address = function.start_ea
while address < function.end_ea:
    lines.append((address, idc.GetDisasm(address)))
    address = idc.next_head(address, function.end_ea + 16)
for index, (address, text) in enumerate(lines):
    if 'D3DCompile' in text and 'call' in text:
        print('---', hex(address))
        for before, line in lines[max(0, index - 22):index + 1]:
            print(hex(before), line)
idapro.close_database()
