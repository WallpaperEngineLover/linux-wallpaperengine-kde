import sys

import idapro

idapro.open_database('wallpaper64.exe', False)
import ida_funcs  # noqa: E402
import idautils  # noqa: E402

for argument in sys.argv[1:]:
    for xref in idautils.XrefsTo(int(argument, 16)):
        function = ida_funcs.get_func(xref.frm)
        print(argument, '<-', hex(xref.frm), hex(function.start_ea) if function else '-', xref.type)
idapro.close_database()
