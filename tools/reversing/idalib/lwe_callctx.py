import sys

import idapro

idapro.open_database('wallpaper64.exe', False)
import ida_funcs  # noqa: E402
import idc  # noqa: E402

function = ida_funcs.get_func(int(sys.argv[1], 16))
target = hex(int(sys.argv[2], 16))[2:].upper()
lines = []
address = function.start_ea
while address < function.end_ea:
    lines.append((address, idc.GetDisasm(address)))
    address = idc.next_head(address, function.end_ea + 16)
for index, (address, text) in enumerate(lines):
    if text.startswith('call') and target in text.upper().replace('SUB_', ''):
        print('---', hex(address))
        for before, line in lines[max(0, index - 30):index + 8]:
            print(hex(before), line)
idapro.close_database()
