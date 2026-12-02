# Runs two engine functions under unicorn (kinds): 0 the environment objects' update 0x83546f70, with the objects' virtual
# calls as stubs that log (the cluster's function runs), 1 an object's addition to the light clusters 0x834bc700.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_object_update/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x83546f70, 0x8354734c), (0x834bc700, 0x834bc9c4)))
st = {}
def obj(): return st['objs'][emu.x(0)]
def update(): emu.log(1, emu.x(0))
def view(): emu.log(2, emu.x(0), emu.x(2) & 0xffffffff, *struct.unpack('<20Q', emu.uc.mem_read(emu.x(1), 0xa0)))
def data():
    d = emu.x(1); o = obj(); n, own = o['n'], o['own']
    el, bo = (emu.u64(d + 8 * i) for i in range(2))
    emu.log(3, emu.x(0), n, *own, *struct.unpack('<22Q', emu.uc.mem_read(el, 0x60) + emu.uc.mem_read(bo, 0x50)))
    for i, p in enumerate(own):
        if p: emu.put(d + 8 * i, 'Q', p)
    return n & 0xffffffff
def mask(): emu.log(4, emu.x(0), obj()['mask']); return obj()['mask']
S = [emu.stub(f) for f in (update, view, data, mask)]
fl = lambda rng: struct.pack('<f', rng.choice([0, rng.uniform(-8, 8), rng.uniform(-60, 60)]))
def sphere(rng):
    return struct.pack('<4f', *[rng.uniform(-12, 12) for _ in range(3)], rng.choice([0, 1e-8, rng.uniform(0, 3), rng.uniform(0, 20), -1]))
def cluster(rng):
    c = bytearray(emu.rnd(0x600)); struct.pack_into('<I', c, 0, rng.choice([7, 7, 0xffffffff, 3, 5, 0x2f]))
    struct.pack_into('<I', c, 0x20, rng.choice([0, 1, 2, 6, 0xffffffff])); struct.pack_into('<II', c, 0x44, rng.choice([0, 0xffffffff, 5000, 20000]), rng.choice([0, 0xffffffff, 5000]))
    for i in range(4):
        n = [rng.uniform(-1, 1) for _ in range(3)]; struct.pack_into('<4f', c, 0x78 + 16 * i, *n, rng.uniform(-2, 6))
    for i in range(16): struct.pack_into('<f', c, 0x178 + 4 * i, rng.uniform(-1, 1) if i < 12 else rng.uniform(-9, 9))
    struct.pack_into('<ff', c, 0x238, rng.uniform(-2, 1), rng.uniform(1, 15))
    n = rng.choice([1, 2, 3]); struct.pack_into('<IIQ', c, 0x5d8, n, 0, emu.new(struct.pack('<%dI' % n, *[rng.randrange(6) for _ in range(n)])))
    struct.pack_into('<Q', c, 0x4b8, emu.vtable(v28=emu.s_align, v40=emu.stub_read))
    layout = emu.new(q(emu.new(struct.pack('<IIII', 1, rng.choice([0, 0x10]), 0, 0))))
    struct.pack_into('<QQ', c, 0x4c8, layout, emu.alloc(0x200 * 4 * 4 + 0x100))
    return emu.new(c)
emu.stub_read = emu.stub(lambda: None)

def case(rng, out):
    emu.begin(rng)
    if rng.random() < .5:
        t = rng.choice([0, 0, 1, 3])
        emu.run(out, 1, 0x834bc700, (cluster(rng), t, rng.getrandbits(32), emu.new(sphere(rng)), rng.randrange(2)))
        return
    n = rng.choice([0, 1, 2, 5]); objs, st['objs'] = [], {}
    vt = emu.vtable(v80=S[0], v88=S[1], v98=S[2], ve0=S[3])
    for _ in range(n):
        o = bytearray(emu.rnd(0x100)); struct.pack_into('<Q', o, 0, vt); o[0x60] = rng.choice([1, 1, 0, 3]); a = emu.new(o); objs.append(a)
        el = emu.rnd(0x60); bo = bytearray(emu.rnd(0x50)); struct.pack_into('<I', bo, 0, rng.randrange(2)); bo[0x10:0x20] = sphere(rng)
        st['objs'][a] = dict(n=rng.choice([0, 1, 1, 2, -1]), own=[emu.new(el) if rng.random() < .8 else 0, emu.new(bo) if rng.random() < .8 else 0], mask=rng.choice([0, 1, 2, 7]))
    s = bytearray(emu.rnd(0x2f0))
    s[0x271] = rng.choice([0, 0, 1, 4, 5, 0xfa, 0xff]); struct.pack_into('<I', s, 0x278, rng.choice([0, 1, 5, 0xffffffff]))
    struct.pack_into('<iiQ', s, 0x280, n, n, emu.new(q(*objs) or b'\0'))
    nv = rng.choice([0, 1, 3, 4]); struct.pack_into('<IIQ', s, 0x290, nv, 0, emu.new(emu.rnd(0xc0 * nv) or b'\0'))
    claim = rng.choice([0, 0, 0, 1, n, n + 1]); done = rng.choice([claim, 0])
    struct.pack_into('<4i', s, 0x2b4, rng.choice([0, 0, 1, 2]), claim, rng.randrange(3), done)
    cap = rng.choice([0, 1, 3, 8]); el = bytearray(emu.rnd(0x10 + 0x60 * 8)); struct.pack_into('<i', el, 8, cap)
    struct.pack_into('<QQ', s, 0x2c8, rng.choice([0, emu.new(el), emu.new(el)]), emu.new(emu.rnd(0x50 * 8)))
    cl = [cluster(rng) for _ in range(rng.randrange(3))]
    struct.pack_into('<IIQ', s, 0x2d8, len(cl), 0, emu.new(q(*cl) or b'\0'))
    emu.run(out, 0, 0x83546f70, (emu.new(s), *cl))
main(case, emu.report)
