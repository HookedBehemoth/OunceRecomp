# The calc's jobs under unicorn on random model groups: the whole of job_calc_runner 0x800998a0 without views (0), a group's
# frame update 0x800ad910 (1), the shared groups' worker 0x800995a0 (2), the groups' sort 0x80099350 (3), the visible heads'
# sort 0x800991c0 (4). Run from the image with them: the hash f_836286f0. Stubbed and logged: the resolution's update, the
# frame's first step, the depth biases, the single steps, a group's calc job, a model's cull, the listeners, the callbacks.
# Not logged: the thread's slot and core, the yields. The sleep stands for the other threads: it sets the bits waited for.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/calc_jobs/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

RUN, GROUP, WORKER, SORTG, SORTH = 0x800998a0, 0x800ad910, 0x800995a0, 0x80099350, 0x800991c0
VIEWS = (0x80099a70, 0x8009a388)
emu = Emu(((RUN, VIEWS[0]), (VIEWS[1], 0x8009b764), (GROUP, 0x800adc20), (WORKER, 0x8009988c), (SORTG, 0x800994a4), (SORTH, 0x80099338), (0x835afcb0, 0x835afd20)), code=((0x836286f0, 0x83628768),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84ca3058, 0x84ca2d28): emu.uc.mem_write(G(g), b'\1')
for g in (0x84ca2bc8, 0x84ca2d20): emu.uc.mem_write(G(g), q(0x123456789))
emu.uc.mem_write(G(0x84ca78d0), struct.pack('<I', 7))
DEFBONE, DEFCAST = G(0x84ca30b0), G(0x84ca3010)
st = {}
def dynres():
    emu.log(1, emu.x(0), emu.s(0), emu.u32(emu.x(1)))
    emu.uc.mem_write(emu.x(1) + 8, bytes([st['res'].pop(0)]))
def sleep():
    emu.log(2)
    for o in (0x1f4, 0x1fc, 0x200, 0x208): emu.put(st['mgr'] + o, 'I', st['all'])
def bone():
    emu.log(3, emu.x(0), emu.x(2) & 0xffffffff)
    emu.uc.mem_write(emu.x(1), bytes(emu.uc.mem_read(emu.x(0) + 0x118, 0x30)))
emu.on(0x8034dac0, dynres); emu.on(0x83c62de0, sleep); emu.on(0x83c623e0, lambda: 0)
emu.on(0x83c61cf0, lambda: st['tls']); emu.on(0x83c61f60, lambda: 5); emu.on(0x83c62df0, lambda: None)
emu.on(0x8035c940, lambda: emu.log(4, emu.x(0))); emu.on(0x807ce270, lambda: emu.log(5, emu.x(0)))
emu.on(0x800ad2b0, lambda: emu.log(6)); emu.on(0x807f6960, lambda: emu.log(7, emu.x(0), emu.u32(emu.x(1)), emu.u64(emu.x(1) + 8)))
emu.on(0x802c6a30, lambda: emu.log(8, emu.x(0))); emu.on(0x802d0ca0, lambda: emu.log(13, emu.x(0), emu.x(1))); emu.on(0x800ac970, lambda: emu.log(14, emu.x(0)))
def cull(): emu.log(9, emu.x(0), emu.x(1) & 0xffff, emu.x(2), emu.x(3) & 0xff, emu.x(4), emu.x(5) & 0xffffffff)
emu.on(0x8009bb80, cull)
S_BONE = emu.stub(bone)
S_CAST = emu.stub(lambda: 0 if emu.u32(emu.x(0) + 0x18) & 1 else emu.x(0))
S_LISTEN = emu.stub(lambda: emu.log(10, emu.x(0), emu.x(1), emu.x(2), emu.x(3) & 0xffffffff, emu.x(4) & 0xffffffff))
S_CALL = emu.stub(lambda: emu.log(11, emu.x(0), emu.x(1), emu.x(2) & 0xffffffff, emu.s(0)))

def make_group(rng, pipe, single):
    n = rng.randint(1, 5)
    nodes = emu.alloc(0x38 * n, 8)
    heads = 1 if single else rng.randint(0, min(n, 3)); order = list(range(n)); rng.shuffle(order)
    hp = emu.alloc(8 * max(heads, 1), 8)
    chain = [[] for _ in range(max(heads, 1))]
    for i, k in enumerate(order): chain[i % max(heads, 1)].append(k)
    for k in range(n):
        u = emu.rnd(0x300)
        vt = emu.vtable(v0=DEFCAST if rng.random() < .6 else S_CAST, v78=DEFBONE if rng.random() < .6 else S_BONE)
        skel = emu.rnd(0x48); mats = emu.new(b''.join(struct.pack('<f', rng.uniform(-50, 50)) for _ in range(16 * 3)))
        struct.pack_into('<Q', skel, 0x20, mats)
        struct.pack_into('<Q', u, 0, vt); struct.pack_into('<I', u, 8, rng.getrandbits(8) if rng.random() < .8 else 0)
        struct.pack_into('<Q', u, 0x38, emu.new(bytes(0x31) + bytes([rng.getrandbits(4)]) + bytes(6)))
        struct.pack_into('<I', u, 0x20, rng.randint(0, 5)); struct.pack_into('<Q', u, 0xf8, emu.new(skel))
        for o in (0x2d0, 0x2d4, 0x2d8) + tuple(range(0x118, 0x148, 4)): struct.pack_into('<f', u, o, rng.uniform(-9, 9))
        struct.pack_into('<H', u, 0x2fc, rng.getrandbits(16))
        a = nodes + 0x38 * k
        cb = rng.choice((0, 0, 1, 2)); prev = a + 0x20
        emu.uc.mem_write(a, bytes(emu.rnd(0x38)))
        emu.put(a, 'QQ', emu.new(u), 0); emu.put(a + 0x20, 'QQIi', a + 0x20, a + 0x20, cb if rng.random() < .9 else 0, 0x18)
        emu.put(a + 0x1e, 'B', rng.getrandbits(8) & ~8 | 0x20 * (rng.random() < .6) | 8 * (rng.random() < .1))
        for _ in range(cb):
            o = emu.alloc(0x30, 8); emu.put(o, 'Q', emu.vtable(v0=S_CALL))
            emu.put(prev + 8, 'Q', o + 0x18); emu.put(o + 0x18, 'QQ', prev, a + 0x20); prev = o + 0x18
    for h, c in enumerate(chain):
        emu.put(hp + 8 * h, 'Q', nodes + 0x38 * c[0])
        for x, y in zip(c, c[1:]): emu.put(nodes + 0x38 * x + 8, 'Q', nodes + 0x38 * y)
    g = emu.rnd(0x250)
    struct.pack_into('<I', g, 0x10, n); struct.pack_into('<Q', g, 0x18, nodes); struct.pack_into('<i', g, 0x20, heads); struct.pack_into('<Q', g, 0x28, hp)
    lis = 0
    if rng.random() < .4: lis = emu.new(q(emu.vtable(v20=S_LISTEN)))
    struct.pack_into('<Q', g, 0x48, lis); struct.pack_into('<Q', g, 0x60, pipe)
    prepared = [nodes + 0x38 * rng.randrange(n) for _ in range(rng.choice((0, 0, 1, 3)))]
    struct.pack_into('<i', g, 0x30, len(prepared)); struct.pack_into('<Q', g, 0x38, emu.new(q(*prepared, 0))); g[0x243] = rng.getrandbits(8)
    g[0x240] = rng.getrandbits(8) & ~8 | 8 * (rng.random() < .1); g[0x241] = rng.getrandbits(8) & ~1 | (rng.random() < .1)
    struct.pack_into('<I', g, 0x244, rng.choice((3, 4, 5))); struct.pack_into('<H', g, 0x248, rng.choice((0, 1, 3, 9)))
    struct.pack_into('<hh', g, 0x24c, rng.choice((-1, 0, 0, max(heads, 1) - 1)), rng.choice((-1, 0, 1, 2)))
    return emu.new(g)

def make_pipe(rng, bit, mgr):
    p = emu.alloc(0x3c90, 16)
    emu.uc.mem_write(p, bytes(emu.rnd(0x3c90)))
    W = lambda o, v: emu.put(p + o, 'I', v & 0xffffffff)
    Q = lambda o, v: emu.put(p + o, 'Q', v)
    W(0x130, 0); emu.put(p + 0x3b3b, 'B', 0xff)
    items = [emu.new(bytes(emu.rnd(0x14)) + struct.pack('<I', rng.randint(0, 1))) for _ in range(rng.randint(0, 6))]
    W(0x170, len(items)); Q(0x178, emu.new(b''.join(q(i) for i in items) or bytes(8)))
    for i in range(6): W(0x1b0 + 4 * i, rng.randint(0, 1))
    if rng.random() < .5:
        for i, a in enumerate(items): W(0x1b0 + 4 * i, emu.u32(a + 0x14))
    W(0x3b10, rng.choice((0, 0, 1))); W(0x3bfc, rng.choice((3, 4))); W(0x3b2c, rng.getrandbits(8)); emu.put(p + 0x3b39, 'B', rng.getrandbits(4))
    W(0x3200, rng.getrandbits(32)); Q(0x3270, p); emu.put(p + 0x35c0, 'f', rng.uniform(.1, 2))
    def lst(o, n, single, pre):
        gs = [make_group(rng, p, single) for _ in range(n)]
        W(o, n); Q(o + 8, emu.new(b''.join(q(g) for g in gs) or bytes(8)))
        claims, done = (0, 0) if not pre else (rng.randint(0, n + 1),) * 2
        return claims, done
    for o, c, single in ((0x3240, 0x32c0, True), (0x3250, 0x32c8, False), (0x3260, 0x32d0, False)):
        pre = rng.random() < .15
        claims, done = lst(o, rng.choice((0, 1, 2, 4)), single, pre)
        if pre and rng.random() < .5: done = 0
        W(c, claims); W(c + 4, done)
        if c == 0x32c8 and pre and rng.random() < .5: emu.put(mgr + 0x208, 'I', emu.u32(mgr + 0x208) | bit)
    W(0x3288, 0); W(0x328c, rng.choice((1, 4, 12, 12, 12))); Q(0x3290, emu.alloc(8 * 16, 8)); W(0x32d8, 0); W(0x32dc, 0)
    return p

def case(rng, out):
    emu.begin(rng)
    st.update(tls=rng.choice((0, 1, 4)), res=[])
    kind = rng.choice((0, 0, 0, 1, 2, 3, 4))
    mgr = emu.alloc(0x220, 16); emu.uc.mem_write(mgr, bytes(0x220))
    st['mgr'] = mgr
    if kind == 0:
        n = rng.choice((1, 1, 2)); st['all'] = (1 << n) - 1
        emu.put(mgr + 0x30, 'I', n); emu.put(mgr + 0x1d0, 'I', rng.choice((0, 0, 0, 1, 2, 3)))
        ps = []
        bits = {o: 0 for o in (0x1d8, 0x1dc, 0x1e0, 0x1e8, 0x1f0, 0x1f4, 0x1f8, 0x1fc, 0x200)}
        for i in range(n):
            bit = 1 << i
            p = make_pipe(rng, bit, mgr); ps.append(p)
            for o in (0x3c5c, 0x3c60, 0x3c64, 0x3c68): emu.put(p + o, 'I', 0)
            stage = rng.choice((0, 0, 0, 0, 1, 2, 3, 4, 5))
            st['res'].append(1 if stage == 0 else rng.choice((0, 1)))
            if stage >= 1: bits[0x1d8] |= bit
            if stage >= 2: bits[0x1dc] |= bit; bits[0x1e0] |= bit * (rng.random() < .7)
            if stage >= 3: bits[0x1e8] |= bit; emu.put(p + 0x3c5c, 'I', rng.randint(1, 3))
            if stage >= 4: bits[0x1f0] |= bit; emu.put(p + 0x3c64, 'I', rng.randint(1, 2)); emu.put(p + 0x3c68, 'I', rng.randint(0, 2))
            if stage >= 5: bits[0x1f4] |= bit; bits[0x1fc] |= bit; bits[0x1f8] |= bit * rng.getrandbits(1); bits[0x200] |= bit * rng.getrandbits(1)
        for o, v in bits.items(): emu.put(mgr + o, 'I', v)
        emu.put(mgr + 0x21c, 'B', sum(v << i for i, v in enumerate(st['res'])))   # (the resolution updates' results)
        emu.put(mgr + 0x38, 'Q', emu.new(b''.join(q(p) for p in ps)))
        emu.run(out, 0, RUN, (mgr, st['tls']), (fb(rng.uniform(.01, 1)),))
        return
    p = make_pipe(rng, 1, mgr)
    if kind == 1:
        emu.run(out, 1, GROUP, (make_group(rng, p, False),))
    elif kind == 2:
        arg = emu.new(struct.pack('<IIQ', rng.randint(0, 5), rng.choice((0, 0, 1)), 0))
        emu.run(out, 2, WORKER, (p + 0x31f8, arg))
    elif kind == 3:
        g = [make_group(rng, p, False) for _ in range(rng.choice((0, 1, 2, 3, 9)))]
        for a in g: emu.put(a + 0x20, 'i', rng.randint(0, 4))
        emu.put(p + 0x3250, 'I', len(g)); emu.put(p + 0x3258, 'Q', emu.new(b''.join(map(q, g)) or bytes(8)))
        emu.run(out, 3, SORTG, (p + 0x31f8,))
    else:
        g = [make_group(rng, p, True) for _ in range(rng.choice((0, 1, 2, 3, 9)))]
        emu.put(p + 0x3288, 'I', len(g)); emu.put(p + 0x3290, 'Q', emu.new(b''.join(q(emu.u64(emu.u64(a + 0x28))) for a in g) or bytes(8)))
        emu.run(out, 4, SORTH, (p + 0x31f8,))

main(case, emu.report, 1500)
