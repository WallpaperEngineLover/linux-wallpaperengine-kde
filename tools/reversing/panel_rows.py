#!/usr/bin/env python3
"""Rows a panel builder of wallpaperui.dll (WE 2.9.50) makes, in order, read from its decompile: kind, key, label, arguments (flag bits,
slider ends), options and conditions, with the constants looked up in the dll. Sub panels are followed. The panels: 18025D6F0 particle
elements, 180258490 particle General, 18021DC10 layer Properties, 18021BA40 follow path, 18021C380 path deformation, 1801F4C60 material.

    panel_rows.py <wallpaperui.dll> <dec_all.c> <ea> [ea ...]
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from carry_notes import bodies  # noqa: E402


class PE:
    def __init__(s,p):
        s.d=open(p,'rb').read(); o=struct.unpack_from('<I',s.d,60)[0]; n=struct.unpack_from('<H',s.d,o+6)[0]; z=struct.unpack_from('<H',s.d,o+20)[0]
        s.b=struct.unpack_from('<Q',s.d,o+24+24)[0]; s.s=[struct.unpack_from('<IIII',s.d,o+24+z+40*i+8) for i in range(n)]
    def at(s,a):
        r=a-s.b
        for vs,va,rs,ro in s.s:
            if va<=r<va+rs: return ro+r-va
    def str(s,a):
        o=s.at(a)
        if o is None: return None
        return s.d[o:s.d.index(b'\0',o)].decode('latin1')


def sym(n):
    m=re.search(r'_(18[0-9A-Fa-f]{7})$',n); return pe.str(int(m.group(1),16)) if m else None


KIND={'1802C4080':'number','1802C3DA0':'int','1802C4370':'int','1801E1F00':'intslider','1801E1B80':'slider','1801DFDA0':'vector','1801E5060':'flag','1801E49A0':'bool','1801E2790':'select','1801E15F0':'colors','1802C4650':'number?','1801E24C0':'option','1801E7E90':'cond','1801E7F70':'condrange','1801DE470':'group','1801E0FF0':'?0FF0','1801E0E70':'?0E70','1801E12F0':'?12F0','1801F89B0':'?89B0','1800470F0':'CMP','1801E4380':'?4380'}
def rows(ea,depth=0,seen=None):
    t=F[ea.lower()]
    body=re.sub(r'\n\s+',' ',t[t.index('{'):])
    for m in re.finditer(r'sub_(18[0-9A-F]{7})\(((?:[^()"]|"(?:[^"\\]|\\.)*"|\([^()]*\))*)\)',body):
        f,args=m.groups()
        if '180259000'<=f<='18025DFFF' and f!=ea.upper():
            print('  '*depth+'>>',f); 
            if depth<3: rows(f,depth+1)
            continue
        if f in KIND:
            a=[]
            for s in re.findall(r'"((?:[^"\\]|\\.)*)"|&?(\w*_18[0-9A-F]{7})\b|,\s*(?:\([^()]*\))?(-?(?:0x)?[0-9A-F]+u?)\b|,\s*(v\d+)',args):
                a.append(s[0] or (sym(s[1]) if s[1] else '') or s[2] or (s[3] if s[3] else ''))
            print('  '*depth+KIND[f],a)
        elif f in('180314E70','180078CE0','180314F10'):
            s=re.findall(r'"([^"]*)"',args)
            if s and 'Json' not in s[0]: print('  '*depth+'str',s)
            elif f=='180314F10': print('  '*depth+'num',args.split(',')[-1].strip())


if __name__ == '__main__':
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    pe = PE(sys.argv[1])
    F = bodies(sys.argv[2])
    for a in sys.argv[3:]:
        rows(a)
