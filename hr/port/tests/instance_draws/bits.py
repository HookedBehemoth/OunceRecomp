import pickle,re,collections
res=pickle.load(open('res.pkl','rb'))
def sem(L):
    c=collections.Counter()
    for l in L:
        l2=re.sub(r'[xw]R\d+','r',l); l2=re.sub(r'\b[LF][0-9a-f]+\b','T',l2)
        if re.match(r'(stp|ldp|sub|add) .*sp',l2) and 'sp' in l2: continue
        if l2.startswith(('mov r, r','stur','ldur r, [sp')) : continue
        c[l2]+=1
    return c
S={k:sem(L) for k,(a,b,L) in res.items()}
def diff(a,b):
    p=S[b]-S[a]; m=S[a]-S[b]
    return dict(p),dict(m)
print('42 vs 46',diff(42,46))
names={1:'gate',2:'list',4:'pq',8:'sel20',16:'sel40',32:'sel80'}
for bit in (1,2,4,8,16,32):
    print('=== bit',names[bit])
    sigs=collections.Counter()
    for k in range(3,64):
        if k&bit or (k|bit)>63 or k<3: continue
        kb=k|bit
        if k in (0,1,2) or k==2: continue
        p,m=diff(k,kb)
        sigs[(tuple(sorted(p.items())),tuple(sorted(m.items())))]+=1
    for s,n in sigs.most_common(4): print(n, s)
