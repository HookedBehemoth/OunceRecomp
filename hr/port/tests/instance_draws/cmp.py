import pickle,difflib
res=pickle.load(open('res.pkl','rb'))
groups={}
for k,(lo,hi,L) in res.items(): groups.setdefault(tuple(L),[]).append(k)
print('distinct bodies',len(groups)); print([g for g in groups.values() if len(g)>1])
def d(a,b):
    A,Bb=res[a][2],res[b][2]
    sm=difflib.SequenceMatcher(None,A,Bb,autojunk=False)
    return sum(max(i2-i1,j2-j1) for t,i1,i2,j1,j2 in sm.get_opcodes() if t!='equal')
for k in range(3,64):
    if (k>>2)&2 and not (k>>2)&1:  # sel20 set, bit0 clear
        print('pq toggle',k,k+4,d(k,k+4))
