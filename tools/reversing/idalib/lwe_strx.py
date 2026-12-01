import re
import sys

import idapro

idapro.open_database('wallpaper64.exe', False)
import ida_funcs  # noqa: E402
import idautils  # noqa: E402

pattern = re.compile(sys.argv[1], re.I)
for string in idautils.Strings():
    text = str(string)
    if pattern.search(text):
        refs = []
        for xref in idautils.XrefsTo(string.ea):
            function = ida_funcs.get_func(xref.frm)
            refs.append(hex(function.start_ea) if function else hex(xref.frm))
        print(hex(string.ea), repr(text[:70]), sorted(set(refs))[:6])
idapro.close_database()
