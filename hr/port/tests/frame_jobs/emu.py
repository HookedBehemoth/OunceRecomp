# The frame's jobs 0x8034dac0 (kind 0: the listener's jobs through its own override, so the inlined handlers do not run), the
# views' flags and depth biases 0x807ce270 (kind 1) and the effects' single calc 0x800ad2b0 (kind 2) under unicorn. Logged
# calls: the two objects' updates, the pipeline's virtual +0x1c8, the effects' update, the listener, the work items, the
# view's last step, camera 4, the effects' calc, the groups' calc, the tick (it counts up).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/frame_jobs/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *

JOBS, BIAS, CALC = 0x8034dac0, 0x807ce270, 0x800ad2b0
# (the first range's inlined handlers 0x8034db78..0x8034dcc4 and 0x8034dd00..0x8034ddb8 and the switch bodies are left out)
emu = Emu(((JOBS, 0x8034db78), (0x8034dccc, 0x8034dcf4), (0x8034ddb8, 0x8034e0d8), (0x8034e0d8, 0x8034e128), (0x8034eb2c, 0x8034eb5c),
           (0x8034ebfc, 0x8034ec54), (0x8034ec64, 0x8034ed2c), (0x8034ed38, 0x8034ed50), (0x8034ed64, 0x8034edc8),
           (BIAS, 0x807ce628), (CALC, 0x800ad840)), ((JOBS, 0x8034ee70), (0x8007f690, 0x8007f6a0), (0x807ce1f0, 0x807ce270)))
uc = emu.uc
lo = lambda i: emu.x(i) & 0xffffffff
emu.on(0x83c62df0, lambda: emu.log(1))                                     # yield
emu.on(0x83627340, lambda: emu.log(2, emu.x(0)))                           # object +0x32f8
emu.on(0x836ccb20, lambda: emu.log(3, emu.x(0)))                           # object +0x3b68
emu.on(0x8034d980, lambda: emu.log(4, emu.x(0)))                           # the effects' update
emu.on(0x83c62460, lambda: emu.log(5, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(6, emu.x(0)))   # the mutex
emu.on(0x807ce630, lambda: emu.log(7, emu.x(0), emu.x(1)))
emu.on(0x8035a410, lambda: emu.log(8, emu.x(0), lo(1), emu.x(2), emu.x(3), emu.x(4)))
emu.on(0x836c06d0, lambda: emu.log(9, emu.x(0)))
emu.on(0x800ad840, lambda: emu.log(10, emu.x(0), lo(1), lo(2)))
emu.on(0x836d3640, lambda: emu.log(11, emu.x(0)))
tick = [0]
def get_tick():
    tick[0] += 0x123; emu.log(12); return tick[0]
emu.on(0x83c61fd0, get_tick)
V1C8 = emu.stub(lambda: emu.log(20, emu.x(0), lo(1), lo(2) & 1))
JOB = emu.stub(lambda: emu.log(21, emu.x(0), lo(1), emu.x(2), lo(3)))
VIEW = emu.stub(lambda: emu.log(22, emu.x(0), lo(1), emu.x(2), emu.x(3)))
FRAME = emu.stub(lambda: emu.log(23, emu.x(0), lo(1), emu.x(2)))
ITEMS = emu.stub(lambda: emu.log(24, emu.x(0), emu.x(1)))
ITEM = emu.stub(lambda: emu.log(25, emu.x(0), emu.x(1)))
G_VFX = 0x84ea2ea8

def manager(rng, registered):
    m = bytearray(0x1a88)
    sysm = bytearray(0x2240); struct.pack_into('<i', sysm, 0x28, rng.randint(1, 16)); struct.pack_into('<i', sysm, 0x2238, rng.getrandbits(4))
    struct.pack_into('<Q', m, 0x1030, emu.new(sysm)); struct.pack_into('<I', m, 0x1378, rng.getrandbits(32))
    for g in range(16):
        n = rng.randint(0, 4); items = rng.sample(registered, n) if len(registered) >= n else []
        struct.pack_into('<%dQ' % len(items), m, 0x1460 + 0x50 * g, *items); struct.pack_into('<i', m, 0x1460 + 0x50 * g + 0x40, len(items))
    struct.pack_into('<4Q', m, 0x1960, *(rng.getrandbits(40) for _ in range(4)))
    struct.pack_into('<QB', m, 0x1a10, rng.getrandbits(30), rng.choice((0, 0, 1, 1, 2, 3)))
    a = emu.new(m); uc.mem_write(G_VFX, q(a)); emu.put(DATA + 8, 'Q', a); return a

def case(rng, out):
    emu.begin(rng)
    kind = rng.randrange(3); pick = lambda *v: rng.choice(v)
    others = [emu.alloc(0x70) for _ in range(5)]
    effects = emu.new(emu.rnd(0x68))
    man = manager(rng, others + [effects])
    if kind == 2:
        tick[0] = 0
        emu.run(out, 2, CALC, (man,)); return
    p = bytearray(0x3d00)
    for o in (0x3b14, 0x3b18, 0x3b1c): struct.pack_into('<I', p, o, rng.getrandbits(32))
    p[0x32a0:0x32a2] = rng.randbytes(2)
    nview, ncfg = rng.randint(0, 3), rng.randint(1, 2)
    opt = bytearray(rng.randbytes(0x2000))
    for o in (0x4c0, 0x680, 0x6a0, 0x6c0, 0x1188, 0x1548): opt[o] = pick(0, 1, 1)
    for o in (0x1008, 0x1028, 0x1048, 0x1068, 0x1088, 0x10a8, 0x1c38, 0x1c58): struct.pack_into('<f', opt, o, rng.randint(-99, 99) / 8)
    struct.pack_into('<Q', p, 0x168, emu.new(opt))
    z = bytearray(0x600); z[0x580] = pick(0, 1, 1, 2); struct.pack_into('<Q', p, 0x1b60, emu.new(z))
    z = bytearray(0x600); z[0x540] = pick(0, 1, 1, 2); struct.pack_into('<Q', p, 0x2f08, emu.new(z))
    for o in (0x30f0, 0x3b70, 0x32f8, 0x3b68, 0x32f0): struct.pack_into('<Q', p, o, pick(0, emu.alloc(0x200)))
    if struct.unpack_from('<Q', p, 0x32f0)[0]:
        w = bytearray(0x20); struct.pack_into('<IIBB', w, 0x10, rng.getrandbits(32) | pick(0, 0x100, 0x100), rng.getrandbits(32), pick(0, 3, 15, 16, rng.getrandbits(5)), pick(0, 1, 2, 3, 4, 0xff) & 0xff)
        struct.pack_into('<Q', p, 0x32f0, emu.new(w))
    struct.pack_into('<Q', p, 0x1f0, rng.getrandbits(40)); struct.pack_into('<Q', p, 0x3b80, effects)
    cfg = emu.alloc(0x53d8 * ncfg)
    for k in range(ncfg): emu.put(cfg + 0x53d8 * k + 0x1c8, 'I', rng.getrandbits(32) & ~(8 if rng.random() < .5 else 0))
    struct.pack_into('<Q', p, 0x1b70, emu.new(struct.pack('<QIIQ', 0, ncfg, 0, cfg)))
    if rng.random() < .8:
        struct.pack_into('<Q', p, 0x3b60, emu.new(bytearray(q(emu.vtable(v30=JOB, v40=FRAME, v48=VIEW, v90=ITEMS))) + bytearray(0x78)))
    nitem = rng.randint(0, 2)
    items = [emu.new(q(emu.vtable(v60=ITEM), 0, 0)) for _ in range(nitem)]
    struct.pack_into('<IxxxxQ', p, 0x170, nitem, emu.new(q(*items, 0)))
    # the views
    views = emu.alloc(0x5548 * nview + 16)
    for k in range(nview):
        v = bytearray(0x5548); v[8], v[10] = pick(0, k, 1, 5), rng.getrandbits(8)
        struct.pack_into('<H', v, 0xc, rng.getrandbits(16)); v[0x2e8] = rng.getrandbits(8)
        h = bytearray(0x8f0); h[0x8e9] = rng.getrandbits(8); struct.pack_into('<Q', v, 0x5f0, emu.new(h))
        s = bytearray(0x108); n = pick(0, 1, 3, -1, 32, 34)
        struct.pack_into('<32i', s, 0x78, *(rng.randrange(16) for _ in range(32))); struct.pack_into('<i', s, 0xf8, n)
        struct.pack_into('<Q', v, 0x5f8, emu.new(s))
        struct.pack_into('<HB', v, 0x54dc, rng.getrandbits(16) | pick(0, 1, 1), rng.getrandbits(8))
        uc.mem_write(views + 0x5548 * k, bytes(v))
    struct.pack_into('<IxxxxQ', p, 0x130, nview, views)
    # the clocks, the two objects at job 1's end
    struct.pack_into('<ff', p, 0x3b3c, pick(1, .5, 2), 0)
    for k in range(4): struct.pack_into('<ff', p, 0x3bd8 + 8 * k, pick(0, 4, 600, -1, .75), rng.randint(0, 5000) / 8)
    w = emu.new(struct.pack('<II', rng.getrandbits(32), rng.getrandbits(32)))
    o = bytearray(0x28); struct.pack_into('<Q', o, 8, w); o[0x21] = rng.getrandbits(8); struct.pack_into('<Q', p, 0x38, emu.new(o))
    r = bytearray(0x250); struct.pack_into('<i', r, 0x20, pick(0, 1, 5, -1)); r[0x241] = pick(0, 0, 0, 4, 1, 2); r[0x24a] = rng.randrange(2)
    que = bytearray(0x3260); que[0x3200] = pick(1, 1, 3, 0)
    for k in range(2): struct.pack_into('<iiQ', que, 0x3240 + 16 * k, rng.randint(0, 3), 2, emu.alloc(16))
    struct.pack_into('<Q', r, 0x60, emu.new(que)); struct.pack_into('<Q', p, 0x3300, emu.new(r))
    taken = pick(0, 0, 0, 1, 2, 5, 0x22, 0x23, 0x30)
    struct.pack_into('<ii', p, 0x3c54, taken, pick(taken, 0, 1))
    struct.pack_into('<Q', p, 0, emu.vtable(**{'v%x' % 0x40: 0}))
    L = emu.alloc(len(p))
    vt = bytearray(0x200); struct.pack_into('<Q', vt, 0x1c8, V1C8); struct.pack_into('<Q', p, 0, emu.new(vt))
    uc.mem_write(L, bytes(p))
    if kind == 0: emu.run(out, 0, JOBS, (L, emu.new(struct.pack('<III', rng.randrange(4), pick(0, 0, 0, 2), 0))), (fb(pick(1, 2, .5)),))
    else: emu.run(out, 1, BIAS, (L,))

main(case, emu.report, 3000)
