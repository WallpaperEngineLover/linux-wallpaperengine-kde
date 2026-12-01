#!/usr/bin/env python3
"""Dumps the TEXB0004 structure of a .tex: conditions and, per mipmap, the variant patches (group, key, rectangle, bytes).

    tex_variants_dump.py <file.tex>

Made a texture with variants through wine/we_compile.sh (WE_COMPILE_SIBLINGS=1, "variants" in the .tex-json: [{"name": ..., "options": [{"file": "materials/v.png", "blend": "alphablend", "variantcondition": "name"}]}]) and read it with this. TextureCompiler.cpp writes the same bytes for rgba8888.
"""
import struct,sys
d=open(sys.argv[1],'rb').read()
i=d.index(b'TEXI0001')+9
fmt,flags,tw,th,iw,ih,clr=struct.unpack_from('<IIIIIII',d,i); i+=28
print('TEXI format',fmt,'flags',flags,'tex',tw,th,'img',iw,ih)
j=d.index(b'TEXB0004')+9
imgs,ff,cc=struct.unpack_from('<III',d,j); j+=12
print('images',imgs,'freeimage',ff,'conditions',cc)
for _ in range(cc):
    g,k,fl=struct.unpack_from('<III',d,j); j+=12
    e=d.index(b'\0',j); print(' cond group',g,'key',k,'flags',fl,d[j:e]); j=e+1
for im in range(imgs):
    mips,=struct.unpack_from('<I',d,j); j+=4
    print('mips',mips)
    for m in range(mips):
        w,h,comp,unc,size=struct.unpack_from('<IIIII',d,j); j+=20
        print(' mip',m,w,h,'lz4',comp,'unc',unc,'size',size); j+=size
        if cc:
            gc,=struct.unpack_from('<I',d,j); j+=4
            for _ in range(gc):
                pc,=struct.unpack_from('<I',d,j); j+=4
                for _ in range(pc):
                    grp,key,x,y,pw,ph,pf,ds=struct.unpack_from('<IIIIIIiI',d,j); j+=32
                    print('   patch group',grp,'key',key,'rect',x,y,pw,ph,'format',pf,'bytes',ds); j+=ds
print('end',j,len(d))
