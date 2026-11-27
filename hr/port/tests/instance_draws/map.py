import capstone,re,struct,collections,sys
img=open('work/re/oot/export/image.bin','rb').read();B=0x80000000
T=0x84c304a0
ents=[struct.unpack_from('<QQ',img,T-B+16*i) for i in range(512)]
assert all(a==0 for f,a in ents)
fs=[f for f,a in ents]
md=capstone.Cs(capstone.CS_ARCH_ARM64,capstone.CS_MODE_ARM)
loops=sorted(set(f for f in fs if 0x8366d820<=f<0x836a8c6c))
def key(i): return (1 if i&2 else 0)|(2 if i&8 else 0)|((i>>5)<<2)
# bl targets of each loop
def bls(s,e):
    out=[]
    for a,sz,mn,op in md.disasm_lite(img[s-B:e-B],s):
        if mn=='bl': out.append(int(op[1:],16))
    return out
ends={s:(loops[k+1] if k+1<len(loops) else 0x836a8c6c) for k,s in enumerate(loops)}
cnt=collections.Counter()
per={}
for i,f in enumerate(fs):
    if not (0x8366d820<=f<0x836a8c6c): continue
    b=bls(f,ends[f]); per[i]=b
    for t in b: cnt[t]+=1
print('bl target counts', [(hex(a),n) for a,n in cnt.most_common(12)])
common={t for t,n in cnt.items() if n>60}
print('common',sorted(hex(t) for t in common))
m=collections.defaultdict(set)
for i,b in per.items():
    if i&1: continue  # stored list
    ex=tuple(t for t in b if t not in common)
    m[key(i)].add(ex)
res={}
for k in range(64):
    print(k,[tuple(hex(x) for x in s) for s in m[k]])
    s=m[k]
    if len(s)==1 and len(next(iter(s)))<=1: res[k]=(next(iter(s)) or (0,))[0]
src=open('hr/port/render/instance_drawers.h').read()
tab=[int(x,16) for x in re.findall(r'^\s+(0x[0-9a-f]+|0),\s+//\s*\d+:',src,re.M)]
print('mismatch', [(k,hex(res.get(k,-1)),hex(tab[k])) for k in range(64) if res.get(k,-1)!=tab[k]])
