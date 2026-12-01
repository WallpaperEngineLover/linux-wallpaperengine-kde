import sys

import idapro

idapro.open_database('wallpaper64.exe', False)
import idc  # noqa: E402

address, end = int(sys.argv[1], 16), int(sys.argv[2], 16)
while address < end:
    print(hex(address), idc.GetDisasm(address))
    address = idc.next_head(address, end + 16)
idapro.close_database()
