import json,math,sys
O='/home/claude/.claude/lwe_skinweights_oracle/paint/'
A=json.load(open(O+'ringb_psub2.json'))['puppet']['vertices']; B=json.load(open(O+'ringb_psm.json'))['puppet']['vertices']
MODE=sys.argv[1] if len(sys.argv)>1 else 'A'
def setw(ids,ws,bone,target,s,norm):
    ids=ids[:];ws=ws[:]
    if bone in ids: k=ids.index(bone)
    else:
        k=None
        for j in range(4):
            if ws[j]==0: k=j;break
        if k is None: k=min(range(4),key=lambda j:ws[j])
        ws[k]=0
    ids[k]=bone
    ws[k]=(target-ws[k])*s+ws[k]
    return ids,ws
S=1.3829
dabs=[((413-0.25+20*k/12-615)/S,(350-(433+0.75-20*k/12))/S) for k in range(13)]
V=[]
for a in A:
    X,Y=[float(t) for t in a['position'].split()[:2]]
    V.append({'p':(X,Y),'ids':[int(t) for t in a['indices'].split()],'ws':[float(t) for t in a['weights'].split()],'id':a['id']})
R=20.0; s=0.51
for (cx,cy) in dabs:
    area=[v for v in V if math.hypot(v['p'][0]-cx,v['p'][1]-cy)<=R]
    tot={}
    for v in area:
        for i,w in zip(v['ids'],v['ws']): tot[i]=tot.get(i,0)+s*w
    allowed=set(sorted(tot,key=lambda b:-tot[b])[:4])
    maps=[]
    for j in area:
        m={}
        for v in area:
            if v is j: continue
            d=math.dist(j['p'],v['p']); f=1-min(d/R,1)
            if f>1.1754944e-38:
                for i,w in zip(v['ids'],v['ws']):
                    if w!=0 and i in allowed: m[i]=m.get(i,0)+f*w
        maps.append(m)
    for j,m in zip(area,maps):
        ent=sorted(m.items(),key=lambda e:-e[1])[:4]
        tsum=sum(m.values())
        for b,val in ent:
            tgt={'A':val,'B':val/tsum if tsum>0 else 0,'C':min(val,1.0)}[MODE]
            j['ids'],j['ws']=setw(j['ids'],j['ws'],b,tgt,s*0.025,False)
        sm=sum(j['ws'])
        if sm>1.1754944e-38: j['ws']=[w/sm for w in j['ws']]
bad=0;worst=0
for v,b in zip(V,B):
    oi=[int(t) for t in b['indices'].split()]; ob=[float(t) for t in b['weights'].split()]
    pw={};ow={}
    for i,w in zip(v['ids'],v['ws']): pw[i]=pw.get(i,0)+w
    for i,w in zip(oi,ob): ow[i]=ow.get(i,0)+w
    err=max(abs(pw.get(i,0)-ow.get(i,0)) for i in set(pw)|set(ow)); worst=max(worst,err)
    if err>1e-4: bad+=1; 
    if err>1e-4 and bad<6: print(v['id'],[round(x,5) for x in (pw.get(25,0),ow.get(25,0))])
print(MODE,'mismatches',bad,'worst',worst)
