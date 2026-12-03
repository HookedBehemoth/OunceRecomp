# Removes the off branch and the checks of every hook but KEEP, and whole hooks of DELETE. Idempotent; run in a checkout.
import re,sys,csv,collections,os
W=sys.argv[1]+'/games/oot/patches/'
KEEP={int(x,16) for x in open(os.path.dirname(os.path.abspath(__file__))+'/keep.txt').read().split()}
DEL={int(r['address'].split()[0],16) for r in csv.DictReader(open(os.path.dirname(os.path.abspath(__file__))+'/hooks.tsv'),delimiter='\t',quoting=csv.QUOTE_NONE) if r['group'].startswith('0 ')}
def close(s,i):
    o,c={'(':')','{':'}'}[s[i]],0; o=s[i]; e={'(':')','{':'}'}[o]
    while True:
        if s[i]=='"':
            i+=1
            while s[i]!='"': i+=2 if s[i]=='\\' else 1
        elif s.startswith('/*',i): i=s.index('*/',i)+1
        elif s[i]==o: c+=1
        elif s[i]==e:
            c-=1
            if c==0: return i
        i+=1
def stmt(s,i):  # end of the statement that starts at i (after white space)
    while s[i].isspace(): i+=1
    if s[i]=='{': return close(s,i)+1
    if re.match(r'(if|while|for)\b',s[i:]):
        j=close(s,s.index('(',i)); e=stmt(s,j+1); m=re.match(r'\s*else\b',s[e:])
        return stmt(s,e+m.end()) if m and s[i:i+2]=='if' else e
    while s[i]!=';':
        if s[i] in '({': i=close(s,i)
        i+=1
    return i+1
def ifs(b,pat):  # yields (start,cond,then span,else span)
    for m in re.finditer(r'\bif \(',b):
        j=close(b,m.end()-1); c=b[m.end():j]
        if re.search(pat,c):
            t=stmt(b,j+1); e=re.match(r'\s*else\b',b[t:]); 
            return m.start(),c,(j+1,t),((t+e.end(),stmt(b,t+e.end())) if e else None)
def inner(x):
    x=x.strip()
    return x[1:-1].strip() if x.startswith('{') else x
def cut(b,s,e,new=''):
    if not new:
        ls=b.rfind('\n',0,s)+1
        if not b[ls:s].strip() and b[e:e+1]=='\n': return b[:ls]+b[e+1:]
    return b[:s]+new+b[e:]
def clean(b,left):
    for _ in range(200):
        r=ifs(b,r'^!api$|^!api \|\| spine_check_mode\(\) == SPINE_CHECK_GAME(?= \|\||$)|^spine_check_mode\(\) == SPINE_CHECK_GAME$')
        if r:
            st,c,t,e=r
            rest=re.sub(r'^!api( \|\| spine_check_mode\(\) == SPINE_CHECK_GAME)?( \|\| )?','',c)
            if c.startswith('spine_check_mode'): rest=''
            if rest: b=b[:st]+'if ('+rest+')'+b[t[0]:]
            else: b=cut(b,st,e[1] if e else t[1],inner(b[e[0]:e[1]]) if e else '')
            continue
        r=ifs(b,r'^alternate(d)? == 1$')
        if r and r[3]: b=cut(b,r[0],r[3][1],inner(b[r[3][0]:r[3][1]])); continue
        r=ifs(b,r'^alternate(d)?$')
        if r and not r[3]: b=cut(b,r[0],r[2][1]); continue
        r=ifs(b,r'^checked( && .*)?$')
        if r: b=cut(b,r[0],r[3][1] if r[3] else r[2][1],inner(b[r[3][0]:r[3][1]]) if r[3] else ''); continue
        # the check's own side of a hook that compares by hand
        r=ifs(b,r'^!?spine_check_control\(\)( [!=]= 1)?$|^!due \|\| !size .*spine_check_control|^!spine_check_memory_game')
        if r:
            st,c,t,e=r
            if c=='spine_check_control() == 1': b=cut(b,st,e[1] if e else t[1]); continue
            body=inner(b[t[0]:t[1]])
            if re.search(r'\breturn\b',body): b=b[:st]+re.sub(r'\n?\s*return;$','',body)+'\n}'     # (what follows is the check's)
            else: b=cut(b,st,e[1] if e else t[1],body)
            continue
        m=re.search(r'\balternate == 1\s*\? guest_orig\(',b)
        if m:
            j=close(b,m.end()-1); k=re.compile(r'\s*:\s*').match(b,j+1); b=b[:m.start()]+b[k.end():]; continue
        m=re.search(r'for \([^;]*; checked &&',b)
        if m: b=cut(b,m.start(),stmt(b,m.start())); continue
        m=re.search(r'\n    const int quiet = .*?\n    if \(quiet\) \{(.*?)\n        plain\+\+;',b,re.S)
        if m: b=re.sub(r'\n    static int32_t compared, plain, differ;','',b[:m.start()])+'\n    '+m[1].strip()+'\n}'; continue
        m=re.search(r'\bif \(!checked\) return;',b)
        if m: b=b[:m.start()].rstrip()+'\n}'; continue
        m=re.search(r'\bif \(slot <= 8\) ',b)
        if m and 'spine_check_control' in b: b=cut(b,b.rindex('const int32_t slot',0,m.start()),stmt(b,m.start())); continue
        if b.startswith('{') and re.search(r'\n    if \(api\) (return )?',b) and 'target_patch' in b:
            m=re.search(r'\n    if \(api\) ',b); e2=stmt(b,m.end()); b=b[:m.start()]+'\n    '+b[m.end():e2]+'\n}'; continue
        if 'ui_glyph_uploads' in b and re.search(r'\n    if \(api\) \{',b):
            m=re.search(r'\n    if \(api\) ',b); e2=stmt(b,m.end()); b='{\n    const hr_host_api *api = frame_spine();\n    '+re.sub(r'\s*return;$','',inner(b[m.end():e2]))+'\n}'; continue
        m=re.search(r'\bconst int (checked|alternate)\b[^;]*;',b)
        if m: b=cut(b,m.start(),m.end()); continue
        break
    for m in reversed(list(re.finditer(r'\n[ ]*(spine_check_(?!skips|mode|shape)\w+\([^;\n]*;)',b))):
        b=b[:m.start()]+b[m.end():]
    left+=re.findall(r'.*(?:spine_check|spine_alternate|guest_orig|\bchecked\b|\balternate\b|!api).*',b)
    return b
import glob
R=sys.argv[1]+'/'
OUTSIDE=set(re.findall(r'\w+',' '.join(open(x).read() for x in glob.glob(R+'libs/include/engine/*.h')+glob.glob(R+'hrhost/hr_host.h')+glob.glob(W+'*.h')+[R+'libs/include/nvn/nvn_ProcList.h'])))
def sweep(t,n):   # static functions and variables that nothing names any more
    ch=True
    while ch:
        ch=False
        bare=re.sub(r'/\*.*?\*/','',t,flags=re.S)
        for m in re.finditer(r'^(?:static (?!_Static)[^\n;={}()]*?[ *](\w+)(\(|(?:\[[^\]\n]*\])*(?: =|;|,))|GUEST_FN\(0x\w+, \w+, (\w+)|#define (\w+)[ (])',t,re.M):
            nm=m[1] or m[3] or m[4]
            if any(re.match(x,nm) for x in re.findall(r'\b(\w+)##',t)): continue   # (a joined name)
            if nm in OUTSIDE or '##' in t[m.start():m.start()+200].split(chr(10))[0] or len(re.findall(r'\b%s\b'%re.escape(nm),bare))!=1: continue
            a=m.start()
            if m[3]: e=close(t,t.index('(',a))+2
            elif m[4]:
                e=t.index('\n',a)
                while t[e-1]=='\\': e=t.index('\n',e+1)
            elif m[2]=='(':
                e=close(t,m.end()-1)+1
                if t[e]==';': e+=1
                else:
                    k=re.compile(r'\s*\{').match(t,e)
                    if not k: continue
                    e=close(t,k.end()-1)+1
            else:
                if ',' in t[a:t.index(';',a)].split('{')[0] and not '=' in m[2]: continue
                e=a
                while t[e]!=';':
                    if t[e] in '({': e=close(t,e)
                    e+=1
                e+=1
            # its comment, when it stands directly above
            q=a
            while True:
                pr=t.rfind('\n',0,q-1)+1; ln=t[pr:q]
                if q==0 or not ln.strip(): break
                if ln.rstrip().endswith('*/'):
                    o=t.rfind('/*',0,q)
                    if t[t.rfind('\n',0,o)+1:o].strip() or ln.startswith('/* ----'): break
                    q=o; continue
                break
            if t[e:e+1]=='\n': e+=1
            t=t[:q]+t[e:]; n['unused']+=1; ch=True; break
    return t
for f in ('frame_spine.c','frame_spine_draw.c','frame_spine_blocks.c','frame_spine_read.c','frame_spine_foliage.c','ui_spine.c','terrain_spine.c','frame_submit.c'):
    s=open(W+f).read(); left=[]
    s=re.sub(r'    if \(!api \|\| spine_check_mode\(\) == SPINE_CHECK_GAME\) \{ \\\n        guest_orig\([^\n]*\n        return; \\\n    \} \\\n','',s)
    n=collections.Counter(); out='';p=0
    for m in re.finditer(r'^PATCH_(?:FUNC|AT)\((0x[0-9a-f]+),',s,re.M):
        if m.start()<p: continue
        a=int(m[1],16); h=close(s,s.index('(',m.start())); k=s.index('{',h); e=close(s,k)+1
        out+=s[p:m.start()]
        if a in DEL or a==0x80664210:
            n['deleted']+=1; p=e+1
            while True:   # (the comments directly above go with it)
                x=re.search(r'(?:^|\n)(/\*(?:(?!\*/)[\s\S])*\*/)\n$',out)
                if not x or x[1].startswith('/* ----'): break
                out=out[:x.start(1)]

        elif a in KEEP:   # (its own check stays: only the check's game run goes to the game)
            b=s[m.start():e]
            b=b.replace('!api || spine_check_mode() == SPINE_CHECK_GAME','spine_check_mode() == SPINE_CHECK_GAME')
            b=re.sub(r'\(!api(?= \|\||\))','(spine_check_mode() == SPINE_CHECK_GAME',b)
            b=b.replace('spine_alternate_begin("sysbind_system")','spine_alternate_begin_for("sysbind_system", G32(camera + 0xbc))')
            n['kept']+=1; out+=b; p=e
        else:
            mine=[]; b=clean(s[k:e],mine); hd=s[m.start():k]
            if 'guest_orig' not in b: hd=hd.replace(' orig,','',1)
            else: n['still calls the game']+=1
            left+=[m[1]+' '+x.strip()[:130] for x in mine]; n['cleaned']+=1
            out+=hd+b; p=e
        
    out+=s[p:]
    out=sweep(out,n)
    open(W+f,'w').write(out); print(f,dict(n))
    for l in left: print('   ',l)
