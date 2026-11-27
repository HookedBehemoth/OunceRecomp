import capstone,re,struct,collections,sys,pickle
img=open('work/re/oot/export/image.bin','rb').read();B=0x80000000
src=open('hr/port/render/instance_drawers.h').read()
tab=[int(x,16) for x in re.findall(r'^\s+(0x[0-9a-f]+|0),\s+//\s*\d+:',src,re.M)]
md=capstone.Cs(capstone.CS_ARCH_ARM64,capstone.CS_MODE_ARM)
def ins(a): return next(md.disasm_lite(img[a-B:a-B+4],a))
def extent(s):
    # walk reachable code
    seen=set(); work=[s]
    while work:
        a=work.pop()
        while a not in seen:
            seen.add(a)
            _,_,mn,op=ins(a)
            m=re.search(r'#0x([0-9a-f]+)$',op)
            if mn in('ret','retab','br') : break
            if mn=='b':
                t=int(m.group(1),16)
                work.append(t); break
            if (mn.startswith('b.') or mn in('cbz','cbnz','tbz','tbnz')) and m:
                work.append(int(m.group(1),16))
            a+=4
    return min(seen),max(seen)+4
regre=re.compile(r'\b([xw])(\d+)\b')
def body(s):
    lo,hi=extent(s)
    L=[]; regmap={}
    for a,sz,mn,op in md.disasm_lite(img[lo-B:hi-B],lo):
        if mn in('b','bl','cbz','cbnz','tbz','tbnz') or mn.startswith('b.'):
            m=re.search(r'#0x([0-9a-f]+)$',op)
            if m:
                t=int(m.group(1),16)
                op=op[:m.start()]+('L%x'%(t-lo) if lo<=t<hi else 'F%x'%t)
        def rr(m):
            n=m.group(2)
            if n not in regmap: regmap[n]=len(regmap)
            return m.group(1)+'R%d'%regmap[n]
        op=regre.sub(rr,op)
        L.append(mn+' '+op)
    return lo,hi,L
res={}
for k in range(3,64):
    res[k]=body(tab[k])
    print(k,hex(res[k][0]),hex(res[k][1]),len(res[k][2]))
pickle.dump(res,open('res.pkl','wb'))
