# The engine's model view loop: the 64 entries of the table 0x84c30038 (cull_model_views_*, 0x8364f5d0..0x8366c1d0), of
# which 48 are reachable (bit 3 and bit 5 each need bit 4), under unicorn. The callees (the sphere view test, the
# cascade masks, the LOD choice, the query rotation and allocation) run from the image. The objects, the random values,
# the stubs and the region's layout are those of cull_instances_view_e79/emu.py, run here as a module; this file adds
# the views (three, 0x830 each, with the occluder), the cameras' world bounds and 4x4 view, the model's own fields, the
# model-level LOD blocks' records, the instance set's box and sphere, and the records written.
# Stubs: the per-view instance cull (every entry of the table 0x84c2f838 points to its own stub; it logs its entry and
# arguments, returns a random bit and rewrites the record's mask and max depth), the query object's adjust (it moves
# the sphere copy or reads the box copies), a non-default cascade test (direct or through the vtable).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_model_views/emu.py <cases.bin> [n] [seed]
# File: as cull_instances_view_e79's, with 8 args and the entry's index before the args.
import math, os, random, runpy, struct, sys
from unicorn import *
from unicorn.arm64_const import *

here = os.path.dirname(os.path.abspath(__file__))
E = runpy.run_path(os.path.join(here, '..', 'cull_instances_view_e79', 'emu.py'), run_name='e79')
uc, st, D, REGION, STK, STUB, END = E['uc'], E['st'], E['D'], E['REGION'], E['STK'], E['STUB'], E['END']
put, F, fbits, f32, rd, log, ret, reg, xr = (E[k] for k in 'put F fbits f32 rd log ret reg xr'.split())
B, img0 = E['B'], E['img0']
TABLE, ITABLE = 0x84c30038, 0x84c2f838
LO, HI = 0x8364f5d0, 0x8366c1d0

VIEWS, RECS_OUT, ISET2, NEAR, SPHERE, CVT = 0x3a200, 0x3bb00, 0x3bc00, 0x3bd00, 0x3bd40, 0x3bd80
STUB2 = 0x31000000
(S_INST, S_ADJ2, S_CBOX, S_CSPH) = range(20, 24)
SLOT_ADJ, SLOT_BOX, SLOT_SPH = 128, 129, 130
DEF_BOX, DEF_SPH = 0x83565d60, 0x83565e40

# PAC out of the code that runs
for a in range(0x83560000, 0x836c0000, 4):
    w = struct.unpack_from('<I', img0, a - B)[0]
    if w in E['PAC']:
        uc.mem_write(a, struct.pack('<I', E['PAC'][w]))
uc.mem_map(STUB2, 0x1000)
uc.mem_write(STUB2, struct.pack('<I', 0xd65f03c0) * 0x400)
for i in range(128):
    uc.mem_write(ITABLE + 16 * i, struct.pack('<Q', STUB2 + 8 * i))
entries = [struct.unpack('<Q', bytes(uc.mem_read(TABLE + 16 * i, 8)))[0] for i in range(64)]
REACH = [i for i in range(64) if (i & 16) or not (i & 0x28)]

def sreg(n):
    return uc.reg_read(UC_ARM64_REG_S0 + n)

def hook2(uc_, addr, size, ud):
    g = st['g']
    slot = (addr - STUB2) // 8
    x0, x1, x2, x3 = xr(0), xr(1), xr(2), xr(3)
    x4, x5 = uc.reg_read(UC_ARM64_REG_X4), uc.reg_read(UC_ARM64_REG_X5)
    if slot < 128:
        mask, = rd(x1 + 0x10, 'I')
        r = g.getrandbits(1) if g.random() < 0.4 else 1
        new = mask & (g.getrandbits(32) if g.random() < 0.5 else 0xffffffff)
        depth = fbits(g, -60, 10)
        uc.mem_write(x1 + 0x10, struct.pack('<I', new))
        uc.mem_write(x1 + 0x1c, struct.pack('<I', depth))
        if g.random() < 0.3:
            b, = rd(x1 + 0x1b, 'B')
            uc.mem_write(x1 + 0x1b, bytes([b | 2]))
            depth |= 1 << 32
        log(S_INST, [slot, x0, x1, x2 & 0xffffffff, x3, x4 & 0xffffffff, x5 & 0xffffffff, mask], r, (new, depth))
        return ret(r)
    if slot == SLOT_ADJ:
        kind, = rd(x1, 'I')
        mdl, u10, u18 = rd(x1 + 8, 'QQQ')
        view, = rd(x1 + 0x20, 'I')
        cam, sph, bmin, bmax = rd(x1 + 0x28, 'QQQQ')
        if kind == 2:
            s = rd(sph, 'QQ')
            new = s
            if g.random() < 0.6:
                new = tuple(fbits(g, -30, 30) | fbits(g, -30, 30) << 32 for _ in range(2))
                new = (new[0], (new[1] & 0xffffffff) | fbits(g, 0, 12) << 32)
                uc.mem_write(sph, struct.pack('<QQ', *new))
            log(S_ADJ2, [x0, kind | view << 32, mdl, u10, u18, cam, s[0], s[1]], 0, new)
        else:
            a, b = rd(bmin, 'III'), rd(bmax, 'III')
            log(S_ADJ2, [x0, kind | view << 32, mdl, u10, u18, cam, a[0] | a[1] << 32, a[2], b[0] | b[1] << 32, b[2]], 0)
        return ret()
    # the non-default cascade tests: (obj, geometry, arena, skip mask)
    n = 6 if slot == SLOT_BOX else 4
    w = list(rd(x1, '%dI' % n)) + [0, 0]
    r = g.getrandbits(8)
    log(S_CBOX if slot == SLOT_BOX else S_CSPH,
        [x0, w[0] | w[1] << 32, w[2] | w[3] << 32, w[4] | w[5] << 32, x2 & 0xffffffff, x3 & 0xffffffff], r)
    return ret(r)
uc.hook_add(UC_HOOK_CODE, hook2, begin=STUB2, end=STUB2 + 8 * 131)

def case(rng, index):
    mem, globs, args, ownerless = E['case'](rng, 111)
    sp = 0.02 if rng.random() < 0.4 else 0.0
    M, P = E['MODEL'], E['PARAMS']
    k = mem[P + 0x22]
    nviews = rng.choice([1, 1, 2, 3, 3, 0])
    flags = rng.getrandbits(16) | (0x10 if rng.random() < 0.7 else 0)
    mask = rng.getrandbits(32) | (0xff if rng.random() < 0.8 else 0)
    put(mem, M + 0x10, 'H', rng.getrandbits(16) & ~0x200 | (0x200 if rng.random() < 0.05 else 0))
    put(mem, M + 0x12, 'H', rng.getrandbits(16))
    useset = rng.random() < 0.45
    put(mem, M + 0x48, 'Q', D + ISET2 if useset else 0)
    put(mem, M + 0x50, 'Q', D + NEAR if rng.random() < 0.8 else 0)
    put(mem, M + 0x60, 'Q', D + SPHERE)
    put(mem, M + 0x78, 'Q', D + E['UNIT'] + 0x100 if rng.random() < 0.95 else 0)
    put(mem, NEAR + 0x12, 'H', rng.getrandbits(16))
    put(mem, E['QVT'], 'Q', STUB2 + 8 * SLOT_ADJ)
    put(mem, P + 0x23, 'B', rng.choice([0, 0, 1, 2, rng.getrandbits(8)]))
    put(mem, P + 0x24, 'B', rng.getrandbits(8))
    put(mem, P + 0x2c, 'I', rng.getrandbits(32) | (0x20 if rng.random() < 0.7 else 0))
    put(mem, P + 0x31, 'B', rng.getrandbits(8))
    # the cameras: the world box and planes, the 4x4 view by columns, the fade scale; all four near the first's pose
    c0 = E['CAMS']
    rot = [struct.unpack_from('<3f', mem, c0 + 0xa8 + 16 * r) for r in range(3)]
    tr = [struct.unpack_from('<f', mem, c0 + 0xb4 + 16 * r)[0] for r in range(3)]
    for kk in range(4):
        c = c0 + 0x300 * kk
        for col in range(4):
            for row in range(3):
                val = rot[row][col] if col < 3 else tr[row]
                F(mem, c + 0x108 + 0x10 * col + 4 * row, f32(val) if math.isfinite(val) else 0)
        F(mem, c + 0x1cc, f32(rng.uniform(20, 90)))
        F(mem, c + 0x1e4, fbits(rng, 0, 1, sp))
        for e in range(3):
            F(mem, c + 0x250 + 4 * e, fbits(rng, -80, -10, sp))
            F(mem, c + 0x25c + 4 * e, fbits(rng, 10, 80, sp))
        for pl in range(6):
            n = [rng.gauss(0, 1) for _ in range(3)]
            l = math.sqrt(sum(v * v for v in n)) or 1
            for e in range(3):
                F(mem, c + 0x1f0 + 0x10 * pl + 4 * e, f32(n[e] / l))
            F(mem, c + 0x1f0 + 0x10 * pl + 12, fbits(rng, -70, 20, sp))
    def world_sphere(a):
        z = rng.uniform(-60, 8)
        px, py = rng.uniform(-1.3, 1.3) * (abs(z) + 2), rng.uniform(-1.3, 1.3) * (abs(z) + 2)
        t = [v if math.isfinite(v) else 0 for v in tr]
        p = [px - t[0], py - t[1], z - t[2]]
        for c in range(3):
            v = sum(rot[r][c] * p[r] for r in range(3))
            F(mem, a + 4 * c, f32(v) if math.isfinite(v) and rng.random() < 0.99 else fbits(rng, -9, 9, sp))
        F(mem, a + 12, fbits(rng, 0, 10, sp) if rng.random() < 0.9 else fbits(rng, -3, 0))
    world_sphere(SPHERE)
    put(mem, ISET2 + 0x24, 'H', rng.choice([0, 1, 5, 5]))
    for e in range(3):
        c, h = rng.uniform(-60, 60), rng.uniform(0, 12)
        if rng.random() < 0.04: h = -h
        F(mem, ISET2 + 0x74 + 4 * e, f32(c - h) if rng.random() > sp else fbits(rng, 0, 1, 1))
        F(mem, ISET2 + 0x80 + 4 * e, f32(c + h) if rng.random() > sp else fbits(rng, 0, 1, 1))
    world_sphere(ISET2 + 0x8c)
    # the views
    for i in range(3):
        v = VIEWS + 0x830 * i
        put(mem, v, 'HBB', rng.randint(0, 7), rng.getrandbits(8), rng.getrandbits(8))
        F(mem, v + 4, fbits(rng, -60, 10, sp))
        F(mem, v + 8, rng.choice([f32(-1000.0), fbits(rng, -100, 10, sp)]))
        put(mem, v + 0x10, 'I', rng.getrandbits(32) | (0x20 if rng.random() < 0.7 else 0))
        for kk in range(28):
            put(mem, v + 0x18 + 8 * kk, 'Q', D + c0 + 0x300 * (kk % 4))
        put(mem, v + 0x818, 'Q', D + E['OCC'] if rng.random() < 0.8 else 0)
    # the LOD blocks' records
    for v in range(8):
        r = E['LODT'] + 0x100 * v + 0x50
        own = rng.random() < 0.85
        put(mem, r, 'Q', D + r + 0x14 if own else D + E['FORCED'] + rng.randint(0, 0x3f))
        put(mem, r + 0x08, 'I', rng.getrandbits(32))
        put(mem, r + 0x14, 'BBB', rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8) & ~1 | (rng.random() < 0.15))
        put(mem, r + 0x18, 'Q', rng.choice([0, D + E['BLOCKS'] + 0x80 * rng.randint(0, 7)]))
        put(mem, r + 0x20, 'Q', rng.choice([0, D + E['BLOCKS'] + 0x80 * rng.randint(0, 7),
                                             D + E['BLOCKS'] + 0x80 * rng.randint(0, 7)]))
        put(mem, r + 0x28, 'II', rng.choice([0, rng.randint(0, 8), rng.randint(0, 20)]), rng.choice([0, rng.randint(0, 8)]))
        put(mem, r + 0x30, 'Q', rng.getrandbits(64))
        F(mem, r + 0x38, fbits(rng, 0, 1))
        put(mem, r + 0x3c, 'I', rng.getrandbits(32))
    # the cascade sets' test functions
    put(mem, CVT, 'QQQQ', DEF_BOX, DEF_SPH, STUB2 + 8 * SLOT_BOX, STUB2 + 8 * SLOT_SPH)
    for s in range(2):
        a = E['SETS'] + 0x15d0 * s
        put(mem, a, 'Q', D + CVT)
        put(mem, a + 0x1c0, 'QQ', *rng.choice([(DEF_BOX, 0)] * 4 + [(0, 1), (0x10, 1), (STUB2 + 8 * SLOT_BOX, 0)]))
        put(mem, a + 0x1d0, 'QQ', *rng.choice([(DEF_SPH, 0)] * 4 + [(8, 1), (0x18, 1), (STUB2 + 8 * SLOT_SPH, 0)]))
        put(mem, a + 0x250, 'I', rng.choice([0, 1, 2, 3, 4, 4]))
    # the box tests: planes loosely around the origin
    for e in range(4):
        a = E['PLANES'] + 0x628 * e
        put(mem, a + 0x490, 'I', rng.choice([0, 1, 4, 6, 24, 30]))
    for i in range(0x38 * 4):
        mem[RECS_OUT + i] = rng.getrandbits(8)
    a = (D + M, D + VIEWS, nviews, D + RECS_OUT, D + E['K'], mask, flags, args[5])
    return mem, globs, a, ownerless

hits = set()
def cover(uc_, addr, size, ud):
    hits.add(addr)

def run_case(index, mem, globs, args, gseed, cov):
    uc.mem_write(D, bytes(mem))
    for a, b in globs:
        uc.mem_write(a, b)
    st['log'] = []
    st['g'] = random.Random(gseed)
    for i, v in enumerate(args):
        uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X29, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    h = uc.hook_add(UC_HOOK_CODE, cover, begin=LO, end=HI - 4) if cov else None
    try:
        uc.emu_start(entries[index], END, count=3000000)
    finally:
        if h is not None: uc.hook_del(h)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0), list(st['log']), bytes(uc.mem_read(D, REGION))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4800
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    segments = E['segments']
    for c in range(n):
        index = REACH[c % len(REACH)]
        mem, globs, args, ownerless = case(rng, index)
        x0, lg, after = run_case(index, mem, globs, args, rng.getrandbits(64), True)
        out.write(struct.pack('<I8QBI', index, *args, ownerless, st['arena_tls']))
        for before_after in (segments(bytes(mem)), None):
            if before_after is None:
                out.write(struct.pack('<QI', x0, len(lg)))
                for id_, a, r, o in lg:
                    out.write(struct.pack('<I12QQ2Q', id_, *a, r, *o))
                before_after = segments(bytes(mem), after)
            out.write(struct.pack('<I', len(before_after)))
            for o, b in before_after:
                out.write(struct.pack('<II', o, len(b))); out.write(b)
    starts = sorted(entries)
    total, hit, missed = 0, 0, []
    for i in REACH:
        lo = entries[i]
        nx = min([s for s in starts if s > lo], default=HI)
        a = lo
        while a < nx:     # to the entry's end: the code up to the padding before the next entry
            w = struct.unpack_from('<I', img0, a - B)[0]
            if w not in (0, 0xd503201f):
                total += 1
                if a in hits: hit += 1
                else: missed.append(a)
            a += 4
    print('coverage: %d / %d' % (hit, total), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in missed[:60]) or 'none'), file=sys.stderr)

if __name__ == '__main__':
    main()
