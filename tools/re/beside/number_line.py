"""libs' nn::mem::NumberLineAllocator beside the SDK's, call by call: the image's code in emu.py, libs' compiled here.

    work/venv/bin/python -I tools/re/beside/number_line.py [sequences] [seed]

The model for a port of a container the game's own code goes on using. The SDK's own functions (its allocations, frees and
RemoveRange, which libs does not port) build the states: allocated neighbours, spare nodes, a full pool of them, no memory.
Before each ported call the memory goes to number_line.cpp as it is, at the same addresses; after it, the result, the locks,
the callbacks' calls and every byte are compared. What was covered is counted in the last line. Needs the game's image, as
re does; exits 1 on a difference.
"""
import collections
import os
import random
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.dirname(HERE))
import emu

SIDE = os.path.join(root, "work/re/number_line")
os.makedirs(os.path.dirname(SIDE), exist_ok=True)
subprocess.run([os.environ.get("CXX", "clang++"), "-std=c++20", "-O1", "-g", "-fsanitize=undefined", "-fno-sanitize-recover=undefined",
                "-I" + root + "/libs/include", "-I" + root + "/libs/include/vk", HERE + "/number_line.cpp",
                root + "/libs/src/mem/mem_NumberLineAllocator.cpp", "-o", SIDE], check=True)
# (the SDK's functions, by address: the calls of RemoveRange, Allocate and Free are the game's own)
INIT,ADD,SUM,MODE,REMOVE,ALLOC,ALIGNED,FREE=0x850fe000,0x850fe050,0x85100720,0x85100960,0x850fe5a0,0x850feaf0,0x850ff510,0x851000b0
e=emu.Emu.of('oot'); BASE=emu.HEAP
S={}
def malloc(e):
    S['args']+=[0x8379a800,e.x(0),e.x(1)]
    if S['left']==0: return 0
    S['left']-=1; at=(S['next']+15)&~15; S['next']=at+S['args'][-2]+0x40; return at
def free(e): S['frees']+=[0x8379a820,e.x(0),e.x(1)]
def lock(e): S['locks']+=1
def unlock(e): S['locks']+=0x100
class Abort(Exception): pass
e.hook(0x8379a800,malloc); e.hook(0x8379a820,free); e.hook('os_lock_mutex',lock); e.hook('os_unlock_mutex',unlock)
side=None
def spawn():
    global side; side=subprocess.Popen([SIDE],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
spawn()
def native(op,a,b,self,nxt,left,mem):
    side.stdin.write(struct.pack('<8Q',op,a,b,self,nxt,left,len(mem),BASE)+mem); side.stdin.flush()
    t=side.stdout.read(40)
    if len(t)<40: spawn(); return None
    r,n,l,f,g=struct.unpack('<5Q',t); fr=list(struct.unpack('<%dQ'%f,side.stdout.read(8*f))); ar=list(struct.unpack('<%dQ'%g,side.stdout.read(8*g)))
    m=side.stdout.read(len(mem))
    if r==0xdead and op<2: spawn()
    return r,n,l,fr,ar,m
SIZE=0x40000
cov=collections.Counter(); bad=0; cmpd=0
def state(self):
    line=e.u64(self)
    n=e.u64(line+0x3978); k=0; st=collections.Counter()
    while n!=line+0x3950: st[e.u32(n+8)]+=1; n=e.u64(n+0x28); k+=1
    return line,k,st,e.u64(line+0x3920)
def game(fn,*a):
    S['args'],S['frees'],S['locks']=[],[],0
    return e.call(fn,*a,steps=3_000_000).x0
def both(op,fn,self,a,b,args):
    """the call on both sides from the same memory; the game's result"""
    global bad,cmpd
    before=e.read(BASE,SIZE); left,nxt=S['left'],S['next']
    if op==2:
        line,k,st,spare=state(self); cov['spare 0' if spare==0 else 'spare full' if spare>=0x80 else 'spare some']+=1
        if st[3]: cov['with allocated ranges']+=1
        if left<2: cov['malloc fails: %d left'%left]+=1
    try: g=game(fn,*args)
    except emu.Stopped as x: g=str(x)
    n=native(op,a,b,self,nxt,left,before); cmpd+=1
    if isinstance(g,str):
        ok=n is None; cov['neither returns' if ok else 'ONLY ONE RETURNS']+=1
        if not ok: bad+=1; print('game stopped',g,op,hex(a),hex(b))
        return None
    if n is None: bad+=1; print('libs did not return',op,hex(a),hex(b)); return g
    after=e.read(BASE,SIZE)
    if op==2: g&=1
    if op==3: g&=0xffffffff
    if op in(0,1,4): g=0
    mine=(n[0],n[1],n[2],n[3],n[4]); his=(g,S['next'],S['locks'],S['frees'],S['args'])
    if mine!=his or n[5]!=after:
        bad+=1
        if bad<12:
            d=[i for i in range(0,SIZE,4) if n[5][i:i+4]!=after[i:i+4]]
            print('DIFF op',op,hex(a),hex(b),'libs',mine[:3],len(mine[3]),len(mine[4]),'game',his[:3],len(his[3]),len(his[4]),'words',len(d),[(hex(BASE+i),after[i:i+4].hex(),n[5][i:i+4].hex()) for i in d[:6]])
    if op==2:
        cov['added' if g else 'refused']+=1
        if not g and (left==0 or S['left']==0) and len(S['args']): cov['refused: no memory, spares given back' if S['next']!=nxt or e.u64(e.u64(self)+0x3920)!=struct.unpack_from('<Q',before,e.u64(self)-BASE+0x3920)[0] else 'refused: no memory']+=1
        if S['frees']: cov['ranges freed to the callback']+=1
    return g
def fresh(rng):
    e.mu.mem_write(BASE,b'\xcd'*SIZE); S['next']=BASE+0x1000; S['left']=1<<40
    self=BASE+0x100; e.write(self,b'\0'*0x40); safe=rng.random()<.5
    both(0 if safe else 1,INIT,self,0x111,0x222,(self,0x8379a800,0x111,0x8379a820,0x222,int(safe)))
    return self
seqs=int(sys.argv[1]) if len(sys.argv)>1 else 400; rng=random.Random(int(sys.argv[2]) if len(sys.argv)>2 else 7)
def sequence(rng):
    self=fresh(rng); kind=rng.choice(['small','small','mixed','wide','tile','many']); out=BASE+0x200; live=[]; ranges=[]
    span={'small':300,'mixed':4000,'wide':0x1000000,'tile':3000,'many':6000}[kind]
    if kind=='tile':   # adjacent pieces, out of order
        cuts=sorted(rng.sample(range(1,span),40)); todo=list(zip([0]+cuts,cuts+[span])); rng.shuffle(todo)
    for step in range({'many':170}.get(kind,45)):
        if 0x40000-(S['next']-BASE)<0x400: break
        S['left']=rng.choice([0,1]) if rng.random()<.15 else 1<<40
        q=rng.random(); add=kind=='tile' and step<41 or q<(.35 if kind=='many' else .55)
        if kind=='many' and step<150: # many separate pieces, then the line is emptied: nodes beyond 128 spare
            S['left']=1<<40; both(2,ADD,self,step*3,step*3+1,(self,step*3,step*3+1)); ranges.append((step*3,step*3+1)); continue
        if kind=='many' and step==150:
            S['left']=1<<40
            for a,b in ranges: game(REMOVE,self,a,b)
            both(2,ADD,self,0,5000,(self,0,5000)); continue
        if add:
            if kind=='tile' and todo: a,b=todo.pop()
            else:
                a=rng.randrange(span); b=min(a+rng.choice([1,2,rng.randrange(1,40),255,256,257,rng.randrange(1,max(2,span//4))]),0x1000000)
                if ranges and rng.random()<.5:   # touching or overlapping an earlier one
                    x,y=rng.choice(ranges); a,b=rng.choice([(y,y+(b-a)),(max(0,x-(b-a)),x),(x,y),(x+1,y+3),(max(0,x-2),y),(max(0,x-1),y+1)])
                b=min(b,0x1000000)
                if a>=0x1000000: continue
            if rng.random()<.01: b=a; cov['empty range']+=1
            if both(2,ADD,self,a,b,(self,a,b)) is None: break
            if b==a: break
            ranges.append((a,b))
        elif q<.70:
            e.write(out,b'\0'*4); al=rng.random()<.4; n=rng.choice([1,3,rng.randrange(1,60),256,300])
            S['left']=max(S['left'],4); r=game(*((ALIGNED,self,out,n,rng.choice([2,8,64])) if al else (ALLOC,self,out,n)))
            if r&1: live.append(e.u32(out)); cov['allocated']+=1
        elif q<.82 and live: S['left']=max(S['left'],4); game(FREE,self,live.pop(rng.randrange(len(live)))); cov['freed']+=1
        elif q<.90 and ranges: S['left']=max(S['left'],4); a,b=rng.choice(ranges); cov['removed' if game(REMOVE,self,a,b)&1 else 'not removed']+=1
        elif q<.95: both(3,SUM,self,0,0,(self,))
        else: m=rng.randrange(2); both(4,MODE,self,m,0,(self,m))
for s in range(seqs):
    try: sequence(rng)
    except emu.Stopped as x: cov['sequence ended by the game\'s own call: '+str(x)[-60:]]+=1
print(seqs,'sequences,',cmpd,'calls compared,',bad,'differ'); print(dict(cov)); sys.exit(bad!=0)
