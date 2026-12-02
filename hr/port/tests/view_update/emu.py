# Runs the pipeline's views update 0x80074b60 (kind 0), and the listener's default frame job 0x80350b40 (1) and view job
# 0x83b73f10 (2), under unicorn. The cores' lists of handlers are the engine's globals, filled per case. A handler's call,
# the listener's job (kind 0, at times), the core's number, the mutex, the yield and the environment objects' update are
# stubs that log. (The handlers the compiler built into these functions are not used: they are functions of their own.)
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_update/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80074b60, 0x80074d68), (0x80350b40, 0x80350c94), (0x83b73f10, 0x83b74000)), code=((0x80074d68, 0x80075a00), (0x80350c94, 0x80351ba4)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
FRAME, VIEW = 0x84eb56f0, 0x84eb58d0
st = {}
def tls(): emu.log(1, emu.x(0) & 0xffffffff); return st['tls']
def core(): emu.log(2); return st['core']
emu.on(0x83c61cf0, tls); emu.on(0x83c61f60, core)
emu.on(0x83c62460, lambda: emu.log(3, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(4, emu.x(0)))
emu.on(0x83c62df0, lambda: emu.log(5)); emu.on(0x83546f70, lambda: emu.log(6, emu.x(0)))
def invoke():
    e = emu.x(1); emu.log(7, emu.x(0), *([emu.u64(e), emu.u64(e + 8), emu.u32(e + 0x10)] + ([emu.u32(e + 0x14), emu.u32(e + 0x18)] if st['view'] else [])))
INV = emu.stub(invoke)
JOB = emu.stub(lambda: emu.log(8, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2), emu.x(3) & 0xffffffff))

def handlers(rng, base):
    off = rng.choice([0x28, 0x30]); n = rng.choice([0, 1, 3]); at = []
    vt = emu.vtable(v0=INV)
    for _ in range(n):
        h = bytearray(emu.rnd(0x48)); struct.pack_into('<Q', h, 8, vt); at.append(emu.new(h))
    use = st['tls'] - 1 if st['tls'] else st['core']
    st['use'] = use if use < 6 else 0
    st['raw'] = use
    for c in range(6):
        r = base + 0x50 * c; ring = [r + 8] + ([h + off for h in at] if c == st['use'] else [])
        for i, a in enumerate(ring): emu.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])
        emu.put(r + 0x18, 'Ii', len(ring) - 1, off)
    return off, at
def case(rng, out):
    emu.begin(rng); k = rng.randrange(3); st['view'] = k == 2
    st['tls'] = rng.choice([0, 1, 2, 4, 7]); st['core'] = rng.choice([0, 1, 3, 5, 6, 9])
    off, at = handlers(rng, VIEW if k == 2 else FRAME)
    emu.put(DATA + 0x40, 'QQQ3QQQ', VIEW if k == 2 else FRAME, off, len(at), *(at + [0] * 3)[:3], st['use'], st['raw'])   # (for the host)
    l = bytearray(emu.rnd(0x78)); vt = [emu.vtable(v30=0x80350b40), emu.vtable(v30=JOB)]
    own = k == 0 and rng.random() < .4
    struct.pack_into('<Q', l, 0, vt[own]); l[0x70] = rng.choice([1, 1, 3, 0, 0xfe]); l = emu.new(l)
    p = emu.alloc(0x3c90); emu.uc.mem_write(p, bytes(emu.rnd(16) * 0x3c9))
    if k == 0:
        emu.put(p + 0x3b60, 'Q', rng.choice([l, l, l, 0])); emu.put(p + 0x3b20, 'B', rng.choice([0, 1, 0xfe, 0xff]))
        emu.put(p + 0x3c6c, 'i', rng.choice([0, 0, 0x1e, 0x20, 0x21, 0x1f, 40])); a = (p, emu.new(emu.rnd(0x10)))
        emu.run(out, 0, 0x80074b60, (*a, own, l))
    elif k == 1: emu.run(out, 1, 0x80350b40, (l, rng.getrandbits(32), p, rng.getrandbits(5))) 
    else: emu.run(out, 2, 0x83b73f10, (l, rng.getrandbits(32), p, rng.getrandbits(40), rng.getrandbits(32))) 
def report():
    emu.report()
main(case, report)
