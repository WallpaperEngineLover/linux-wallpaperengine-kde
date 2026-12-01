#!/usr/bin/env python3
# compares the bone matrices of a RenderDoc capture of live WE (rd_cbraw.py output, vertex cb of 48 bytes per bone) with the
# DBGSKIN lines of a temporary print in CImage::updatePuppetSkinning: skin_compare.py <cb txt> x <bones> <our log>
import re,sys
# usage: skincmp2.py <cb txt> <cb block name size> <bones> <ours log>
L=open(sys.argv[1]).read().split('\n')
n=int(sys.argv[3])
start=[i for i,l in enumerate(L) if 'size=%d'%(n*48) in l and 'Vertex' in l][0]+1
rows=[]
for l in L[start:start+n*3]:
    m=re.match(r'\s+\[\s*\d+\]\s+(.*)',l)
    if m: rows.append([float(x) for x in m.group(1).split()])
we=[rows[i*3:i*3+3] for i in range(n)]
ours={}
for l in open(sys.argv[4]):
    if l.startswith('DBGSKIN'):
        a=l.split(); ours[int(a[1])]=[float(x) for x in a[2:] if x!='|']
bad=0
for i in range(n):
    w=we[i]; o=ours[i]
    dt=max(abs(w[0][3]-o[4]),abs(w[1][3]-o[5])); dm=max(abs(w[0][0]-o[0]),abs(w[0][1]-o[1]),abs(w[1][0]-o[2]),abs(w[1][1]-o[3]))
    if dt>0.05 or dm>1e-3:
        bad+=1; print(i,'dT=%.2f dM=%.4f'%(dt,dm),'WE t=(%.2f %.2f) m=%s'%(w[0][3],w[1][3],[round(x,4) for x in (w[0][0],w[0][1],w[1][0],w[1][1])]),'ours t=(%.2f %.2f) m=%s'%(o[4],o[5],[round(x,4) for x in (o[0],o[1],o[2],o[3])]))
print('bad',bad,'of',n)
