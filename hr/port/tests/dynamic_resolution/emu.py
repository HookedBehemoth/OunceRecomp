# The dynamic resolution's update 0x807f6960 (with the resolution's step 0x835b3300) under unicorn; the actions' virtual
# calls are logged stubs. Usage (repository root):
# work/venv/bin/python -I hr/port/tests/dynamic_resolution/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *

UPDATE = 0x807f6960
emu = Emu(((UPDATE, 0x807f7250), (0x835b3300, 0x835b3384)))
uc = emu.uc
lo = lambda i: emu.x(i) & 0xffffffff
CALLS = [emu.stub(lambda: emu.log(1, emu.x(0))), emu.stub(lambda: emu.log(2, emu.x(0), lo(1), emu.x(2), lo(3) & 1)),
         emu.stub(lambda: emu.log(3, emu.x(0), lo(1), emu.x(2))), emu.stub(lambda: emu.log(4, emu.x(0), lo(1), emu.x(2)))]
G_TIMES = 0x84ea1dd0

def case(rng, out):
    emu.begin(rng)
    pick = lambda *v: rng.choice(v)
    vt = emu.vtable(v8=CALLS[0], v10=CALLS[1], v18=CALLS[2], v20=CALLS[3])
    t = bytearray(0x58)
    for k in range(2):
        cap = rng.randint(1, 5); pos = rng.randint(0, cap - 1) if rng.random() < .6 else cap + rng.randint(0, cap - 1)
        smp = bytearray(0x18 * 12)
        for i in range(12): struct.pack_into('<f', smp, 0x18 * i + 0x14, rng.randint(0, 400) / 8)
        struct.pack_into('<fQiii', t, 8 + 0x20 * k + 4, rng.randint(0, 400) / 8, emu.new(smp), cap, pos, pick(0, 1, 3))
    nf = rng.randint(0, 3)
    struct.pack_into('<II', t, 0x4c, rng.randint(0, 3), rng.randint(0, 2))
    times = emu.new(t); emu.put(DATA + 8, 'Q', times); uc.mem_write(G_TIMES, q(times))   # (0x84ca2d38 points to it)
    a = emu.alloc(0x588 * nf + 16)
    budget = rng.randint(0, 400) / 8
    for k in range(nf):
        f = bytearray(rng.randbytes(0x588)); p = lambda o, fm, *v: struct.pack_into('<' + fm, f, o, *v)
        tm = lambda: rng.randint(0, 400) / 8
        p(0, 'fff', tm(), tm(), tm())
        acts = [a + 0x588 * k + o for o in (0x20, 0x40, 0x58)][:pick(3, 3, 2, 1, 0)]
        p(0x10, 'i', len(acts)); p(0x18, 'Q', emu.new(q(*acts, 0)))
        p(0x20, 'Q', vt); p(0x28, 'ffffff', pick(1, .5, .75, .9375), pick(.5, .25, 1, 1.5, .96875), pick(1, .5, 64), pick(1, 2, 8), pick(1, .5, 64), pick(1, 2, 8))
        p(0x40, 'Qfff', vt, pick(0, 0, .5, 1, -1), tm() / 8, tm() / 8)
        p(0x58, 'QI', vt, 0); f[0x60] = pick(0, 1); p(0x64, 'ff', tm() / 8, tm() / 8)
        st = pick(0, 1, 2, 3, 4, 4, 2, 3, 5, -1); p(0x70, 'iii', pick(st, st, st, 0, 1), pick(st, st, st, 1, 4), pick(0, 1, 2, 3, 4, 5, -1))
        if st == 4 and rng.random() < .3: p(0, 'f', budget)
        p(0x580, 'I', pick(0, 3, 255, 254, 256, 1000, 0xffffffff))
        uc.mem_write(a + 0x588 * k, bytes(f))
    o = bytearray(0x30)
    struct.pack_into('<iiQIBBHIfff', o, 8, nf, 0, a, 0, pick(0, 1, 1, 1, 1, 3), rng.getrandbits(8), 0, pick(7, 7, 6, 4, 2, 0, rng.getrandbits(32)), budget, pick(0, 2, 10), pick(0, 1, .5, -1))
    np = rng.randint(0, 2)
    pipes = emu.new(q(*(emu.alloc(16) for _ in range(np)), 0))
    emu.run(out, 0, UPDATE, (emu.new(o), emu.new(struct.pack('<iiQ', np, 0, pipes))))

main(case, emu.report, 6000)
