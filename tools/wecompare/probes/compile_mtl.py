#!/usr/bin/env python3
"""compile_mtl.py [work dir] [case ...]: material libraries through the real resourcecompiler64.exe -mdl and lwe-editor-tool obj, compared byte for
byte: which lines count (the importer tells them apart by their first letters), which materials become one, a material called DefaultMaterial, and
which file a `mtllib` line means. The original refuses a library with a word where a number belongs, ours takes it (dhalf, kdspectral, nospace, aniso,
cont, vtone).
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from compile_fbx import compare  # noqa: E402

OBJ = 'mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n'

# a library for the two materials m and n of OBJ
LIBRARIES = {
    'lower': 'newmtl m\nmap_kd a.png\nnewmtl n\nKd 1 0 0\n',
    'upper': 'newmtl m\nmap_KD a.png\nnewmtl n\nKd 1 0 0\n',
    'bigm': 'newmtl m\nMap_Kd a.png\nnewmtl n\nKd 1 0 0\n',
    'lowerkd': 'newmtl m\nkd 1 0 0\nmap_Kd a.png\nnewmtl n\nkd 1 0 0\nmap_Kd a.png\n',
    'kddiff': 'newmtl m\nkd 1 0 0\nmap_Kd a.png\nnewmtl n\nKd 0 1 0\nmap_Kd a.png\n',
    'kdlow2': 'newmtl m\nkd 0 1 0\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'tab': 'newmtl m\n\tmap_Kd a.png\nnewmtl n\n\t map_Kd b.png\n',
    'twice': 'newmtl m\nmap_Kd a.png\nmap_Kd b.png\nnewmtl n\nKd 1 0 0\n',
    'samemtl': 'newmtl m\nmap_Kd a.png\nnewmtl m\nmap_Kd b.png\nnewmtl n\n',
    'empty': 'newmtl m\nmap_Kd\nnewmtl n\nmap_Kd \n',
    'opt': 'newmtl m\nmap_Kd -s 1 1 1 a.png\nnewmtl n\nmap_Kd -clamp on b.png\n',
    'path': 'newmtl m\nmap_Kd tex\\a b.png\nnewmtl n\nmap_Kd ./tex/c.png\n',
    'mapd': 'newmtl m\nmap_d a.png\nnewmtl n\nmap_Ka b.png\n',
    'mapd2': 'newmtl m\nmap_d a.png\nnewmtl n\nmap_d a.png\n',
    'crlf': 'newmtl m\r\nmap_Kd a.png\r\nnewmtl n\r\nmap_Kd b.png\r\n',
    'comment': '# x\nnewmtl m # c\nmap_Kd a.png # c\nnewmtl n\n',
    'trsame': 'newmtl m\nTr 0.5\nmap_Kd a.png\nnewmtl n\nd 0.5\nmap_Kd a.png\n',
    'ns': 'newmtl m\nns 5\nmap_Kd a.png\nnewmtl n\nNs 5\nmap_Kd a.png\n',
    'ni': 'newmtl m\nni 1.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'dhalf': 'newmtl m\nd -halo 0.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'lowill': 'newmtl m\nillum 2\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'kdspectral': 'newmtl m\nKd spectral f.rfl\nmap_Kd a.png\nnewmtl n\nKd 0 0 0\nmap_Kd a.png\n',
    'ke': 'newmtl m\nKe 1 0 0\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'refl': 'newmtl m\nrefl x.png\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'tabsep': 'newmtl\tm\nmap_Kd\ta.png\nnewmtl\tn\nmap_Kd\tb.png\n',
    'nonew': 'map_Kd z.png\nnewmtl m\nmap_Kd a.png\n',
    'trailtab': 'newmtl m\t\nmap_Kd a.png\t\nnewmtl n \nmap_Kd b.png \n',
    'glued': 'newmtl m\nmap_Kda.png\nnewmtl n\n',
    'mapkdlong': 'newmtl m\nmap_Kdx a.png\nnewmtl n\n',
    'NEWMTL': 'Newmtl m\nmap_Kd a.png\nnewmtl n\n',
    'nospace': 'newmtl m\nKd 1 0\nmap_Kd a.png\nnewmtl n\nKd 1 0 0\nmap_Kd a.png\n',
    'illumneg': 'newmtl m\nillum 1.7\nmap_Kd a.png\nnewmtl n\nillum 1\nmap_Kd a.png\n',
    'aniso': 'newmtl m\naniso 0.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'anum': 'newmtl m\na 0.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'noname': 'newmtl\nmap_Kd a.png\nnewmtl m\nnewmtl n\n',
    'nonametab': 'newmtl \nmap_Kd a.png\nnewmtl m\nnewmtl n\n',
    'clamptwice': 'newmtl m\nmap_Kd -clamp on a.png\nnewmtl n\nmap_Kd -clamp ON a.png\n',
    'bigopt': 'newmtl m\nmap_Kd -CLAMP on a.png\nnewmtl n\nmap_Kd -clamp on a.png\n',
    'unkopt': 'newmtl m\nmap_Kd -foo a.png\nnewmtl n\nmap_Kd -cc on b.png\n',
    'type': 'newmtl m\nmap_Kd -type sphere a.png\nnewmtl n\nrefl -type sphere a.png\nmap_Kd b.png\n',
    'refl2': 'newmtl m\nrefl a.png\nnewmtl n\nmap_refl a.png\n',
    'emptythen': 'newmtl m\nmap_Kd a.png\nmap_Kd\nnewmtl n\nmap_Kd b.png\n',
    'emptyd': 'newmtl m\nmap_d\nnewmtl n\nmap_d\n',
    'disp': 'newmtl m\ndisp x.png\nmap_Kd a.png\nnewmtl n\nmap_disp x.png\nmap_Kd a.png\n',
    'dispU': 'newmtl m\nmap_DISP x.png\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'tfl': 'newmtl m\ntr 0.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'ps': 'newmtl m\nPs 1 1 1\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'psone': 'newmtl m\nKd 0.5\nmap_Kd a.png\nnewmtl n\nKd 0.5 0 0\nmap_Kd a.png\n',
    'pr0': 'newmtl m\nPr 0\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'pcr': 'newmtl m\nPcr 0.5\nmap_Kd a.png\nnewmtl n\nPc 0.5\nmap_Kd a.png\n',
    'bump': 'newmtl m\nbump -bm 0.5 x.png\nmap_Kd a.png\nnewmtl n\nbump x.png\nmap_Kd a.png\n',
    'bm1': 'newmtl m\nmap_Kd -bm 0.5 a.png\nnewmtl n\nmap_Kd a.png\n',
    'Norm': 'newmtl m\nNorm x.png\nmap_Kd a.png\nnewmtl n\nnorm x.png\nmap_Kd a.png\n',
    'Bump': 'newmtl m\nBump x.png\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'nsword': 'newmtl m\nNs\nmap_Kd a.png\nnewmtl n\nNs 0\nmap_Kd a.png\n',
    'illumno': 'newmtl m\nillum\nmap_Kd a.png\nnewmtl n\nillum 0\nmap_Kd a.png\n',
    'cont': 'newmtl m\nmap_Kd \\\na.png\nnewmtl n\n',
    'namespace': 'newmtl m x\nmap_Kd a.png\nnewmtl m\nmap_Kd b.png\nnewmtl n\n',
    'lead': '  newmtl m\n  map_Kd a.png\nnewmtl n\n',
    'cube': 'newmtl m\nrefl -type cube_top a.png\nmap_Kd b.png\nnewmtl n\nrefl -type cube_bottom a.png\nmap_Kd b.png\n',
    'quoted': 'newmtl m\nmap_Kd "a b.png"\nnewmtl n\n',
    'mapmm': 'newmtl m\nmap_Kd -mm 0 1 a.png\nnewmtl n\nmap_Kd -o 1 a.png\n',
    'noext': 'newmtl m\nmap_Kd a\nnewmtl n\nmap_Kd .png\n',
    'both': 'newmtl m\nmap_Kd a.png\nmap_d d.png\nnewmtl n\nmap_Kd a.png\nmap_d e.png\n',
    'rma': 'newmtl m\nmap_RMA x.png\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n',
    'emis': 'newmtl m\nmap_Emissive x.png\nmap_Kd a.png\nnewmtl n\nmap_Ke x.png\nmap_Kd a.png\n',
    'noeol': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png',
    'preceding': 'Kd 1 0 0\nmap_Kd z.png\nnewmtl m\nnewmtl n\n',
}

# an obj and the files next to it
FILES = {
    'default_named': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl DefaultMaterial\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'cube.mtl': 'newmtl DefaultMaterial\nmap_Kd a.png\nnewmtl n\n'}),
    'default_named2': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl n\nf 1/1/1 2/2/1 3/3/1\nusemtl DefaultMaterial\nf 2/1/1 4/2/1 3/3/1\n', {'cube.mtl': 'newmtl n\nmap_Kd b.png\nnewmtl DefaultMaterial\nmap_Kd a.png\n'}),
    'default_plain': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl DefaultMaterial\nf 1/1/1 2/2/1 3/3/1\n', {'cube.mtl': 'newmtl DefaultMaterial\n'}),
    'default_noname': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl DefaultMaterial\nf 1/1/1 2/2/1 3/3/1\n', {'cube.mtl': 'newmtl\nmap_Kd a.png\n'}),
    'default_nouse': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n', {'cube.mtl': 'newmtl DefaultMaterial\nmap_Kd a.png\n'}),
    'default_nouse2': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n', {'cube.mtl': 'newmtl\nmap_Kd a.png\n'}),
    'default_before': ('v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\nmtllib cube.mtl\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'cube.mtl': 'newmtl DefaultMaterial\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'default_fold': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl DefaultMaterial\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'cube.mtl': 'newmtl DefaultMaterial\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n'}),
    'default_unknown': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl zz\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'cube.mtl': 'newmtl n\nmap_Kd a.png\n'}),
    'default_macends': ('mtllib cube.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\n', {'cube.mtl': 'newmtl m\rmap_Kd a.png\r'}),
    'fallback': ('mtllib gone.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'fallback.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'nolib': ('v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'nolib.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'fallback2': ('mtllib gone.mtl\nmtllib other.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'fallback2.mtl': 'newmtl m\nmap_Kd a.png\n', 'other.mtl': 'newmtl n\nmap_Kd b.png\n'}),
    'twolibs': ('mtllib a.mtl b.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'a.mtl': 'newmtl m\nmap_Kd a.png\n', 'b.mtl': 'newmtl n\nmap_Kd b.png\n'}),
    'emptylib': ('mtllib\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'emptylib.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'tablib': ('mtllib\tx.mtl\t\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'indentlib': (' mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'sublib': ('mtllib sub\\x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'sub/x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'dotlib': ('mtllib ./x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'caselib': ('mtllib X.MTL\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'latelib': ('v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\nmtllib x.mtl\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'nonl': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'maclib': ('mtllib x.mtl\rv 0 0 0\rv 1 0 0\rv 0 1 0\rv 1 1 0\rvt 0 0\rvt 1 0\rvt 0 1\rvn 0 0 1\rusemtl m\rf 1/1/1 2/2/1 3/3/1\rusemtl n\rf 2/1/1 4/2/1 3/3/1\r', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'bom': ('\ufeffmtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'upper': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nUSEMTL m\nf 1/1/1 2/2/1 3/3/1\nUSEMTL n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'usemtltab': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl\tm\nf 1/1/1 2/2/1 3/3/1\nusemtl\tn\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'usemtlspace': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m x\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m x\nmap_Kd c.png\nnewmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'usemtlcomment': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m # x\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'faceneg': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf -4/-3/-1 -3/-2/-1 -2/-1/-1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'facecomment': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1 # c\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'cr': ('mtllib x.mtl\r\nv 0 0 0\r\nv 1 0 0\r\nv 0 1 0\r\nv 1 1 0\r\nvt 0 0\r\nvt 1 0\r\nvt 0 1\r\nvn 0 0 1\r\nusemtl m\r\nf 1/1/1 2/2/1 3/3/1\r\nusemtl n\r\nf 2/1/1 4/2/1 3/3/1\r\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'vcomment': ('mtllib x.mtl\nv 0 0 0 # c\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'vtone': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'vnjunk': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1 5\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'smooth': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\ns off\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'gsame': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\ng a b\nusemtl m\nf 1/1/1 2/2/1 3/3/1\ng a b\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'curve': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\ncstype bspline\ndeg 3\ncurv 0 1 1 2 3 4\nparm u 0 1\nend\nusemtl m\nf 1/1/1 2/2/1 3/3/1\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
    'objspace': ('mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\no one two\nusemtl m\nf 1/1/1 2/2/1 3/3/1\no one three\nusemtl n\nf 2/1/1 4/2/1 3/3/1\n', {'x.mtl': 'newmtl m\nmap_Kd a.png\nnewmtl n\nmap_Kd b.png\n'}),
}


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_mtl')
    cases = {**{name: (OBJ, {'cube.mtl': library}) for name, library in LIBRARIES.items()}, **FILES}
    wanted = [name for name in cases if name in sys.argv[2:] or len(sys.argv) < 3]
    same = 0
    for name in wanted:
        obj, files = cases[name]
        folder = os.path.join(work, 'models', name)
        os.makedirs(folder, exist_ok=True)
        for file, text in {name + '.obj': obj, **files}.items():
            os.makedirs(os.path.dirname(os.path.join(folder, file)), exist_ok=True)
            open(os.path.join(folder, file), 'w', newline='').write(text)
        same += compare(work, name, os.path.join(folder, name + '.obj'))
    print('%d of %d identical' % (same, len(wanted)))


if __name__ == '__main__':
    main()
