# The whole of cull_cpu_shapes 0x8009bb80 around the view loop, under unicorn on random guest objects: the entry (the
# event, the pass bits, the animation step, the shape spheres and boxes, the instance set), the env cube faces' gate, the
# shapes' view lists with the submesh runs, the push list and the end. The leaves run from the image (the spheres and
# boxes 0x800a8000 / 0x800a8400 / 0x800acd20, the submesh tests 0x800a8120 / 0x800a7f00, the cascade tests, an
# instance's world matrix 0x80828170 and its identity members 0x80a3dfc0 / 0x835b2450).
# Stubs, logged: the view loop (every entry of the table 0x84c30038; it copies the case's records and returns the case's
# result; the inlined copies of entries 19 / 27 / 51 are not taken, the table never holds them), the pass bits' build
# 0x8051f560, the geometry slot 0x8361fde0, the model's vfuncs that are not the default, the
# event sink, the animation items and function, the items' vfuncs, the unit blocks (vfunc +0x2a8), the cube cull. The
# model manager's vfunc +0x10 (the shadow lists; the default's copy inlined here, region F, is model_shadow_lists' test).
# The base objects, the occluder, the cascades and the buffer stubs are cull_instances_view_e79/emu.py's, run as a module.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_shapes/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: 6 u64 args; segments before; u32 log length, entries (u32 id, 12 u64, u64 ret, 2 u64 out);
# segments after.
import math, os, random, runpy, struct, sys
from unicorn import *
from unicorn.arm64_const import *

here = os.path.dirname(os.path.abspath(__file__))
E = runpy.run_path(os.path.join(here, '..', 'cull_instances_view_e79', 'emu.py'), run_name='e79')
uc, st, D, REGION, STK, STUB, END = E['uc'], E['st'], E['D'], E['REGION'], E['STK'], E['STUB'], E['END']
put, F, fbits, f32, rd, log, ret, xr = (E[k] for k in 'put F fbits f32 rd log ret xr'.split())
B, img0 = E['B'], E['img0']
LO, HI = 0x8009bb80, 0x800a3d50
ENTRY = 0x8009bb80
TABLE = 0x84c30038

# ---- the layout (offsets from D) ----
CTX = 0x20000
MODEL, MVT, SINKVT, PB, CACHES, MATS, VARS, LIST = 0x24000, 0x24320, 0x24640, 0x24680, 0x24700, 0x24900, 0x24980, 0x24a40
ENTRIES, SHPTR, ITEMS, IVT, SLOTS, RUNS, RUNLISTS = 0x24a80, 0x24c80, 0x24d00, 0x25000, 0x25100, 0x25400 + 0x800, 0x25e00
FSHP, LODS, SPHIDX, LBOX, LSPH, LINKS, LINKN, LINKT = 0x26200, 0x26400, 0x26900, 0x26980, 0x26f00, 0x27100, 0x27900, 0x27a00
WSPH, WBOX, MTXB, MTX, SUBM, ACC = 0x27c00, 0x27d00, 0x28300, 0x28340, 0x28700, 0x29000
ANIM, ANIML, ANIMI, ANIMP, AVT = 0x29040, 0x290a0, 0x29100, 0x29200, 0x29300
SETO, SETI, INSTP, INST, ISPH, BLOCKREC, VFLAGS = 0x29400, 0x294c0, 0x29540, 0x29580, 0x29a00, 0x29a80, 0x29b00
VIEWS, LISTE, QARR, RECS, CAM, STUBRECS, STUBW, PL, PLE, CAP, CAPS = 0x2a000, 0x2b900, 0x2c300, 0x2c800, 0x2d400, 0x2e300, 0x2e400, 0x2e440, 0x2e480, 0x2e500, 0x2e600
MGR = 0x2fc00
STUB2 = 0x31000000
NAMES = ['views', 'build', 'slot', 'haslist', 'invoke', 'step', 'spheres', 'defget', 'scale',
         'cast', 'ownstep', 'apply', 'animfn', 'parts', 'partbox', 'sphere', 'lodtest', 'password', 'blocks', 'pre', 'cube', 'listen', 'shadow']
ID = {n: 40 + i for i, n in enumerate(NAMES)}
def stub(n): return STUB2 + 0x400 + 8 * NAMES.index(n)

for lo, hi in ((0x8009b7b0, 0x800ad000), (0x805132f0, 0x80513310), (0x80517330, 0x80517360), (0x835b6d70, 0x835b7000),
               (0x835b97a0, 0x835b9b00), (0x83565d00, 0x83566000), (0x83622500, 0x83622800), (0x83607600, 0x83607700),
               (0x836063a0, 0x83606800), (0x801e9390, 0x801e93f0),
               (0x80828170, 0x80828a00), (0x80a3dfc0, 0x80a3e250), (0x835b2450, 0x835b26a0), (0x80c4e1d0, 0x80c4e250)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img0, a - B)[0]
        if w in E['PAC']:
            uc.mem_write(a, struct.pack('<I', E['PAC'][w]))
uc.mem_map(STUB2, 0x1000)
uc.mem_write(STUB2, struct.pack('<I', 0xd65f03c0) * 0x400)
for i in range(64):
    uc.mem_write(TABLE + 16 * i, struct.pack('<Q', STUB2 + 8 * i))
DIRECT = {0x8051f560: 'build', 0x8361fde0: 'slot'}
MEMCPY = (0x83c62370, 0x83c62350, 0x83c623f0)

def sreg(i): return uc.reg_read(UC_ARM64_REG_S0 + i) & 0xffffffff
def lg(n, args, r=0, out=(0, 0)): log(ID[n], args, r, out)

def hook2(uc_, addr, size, ud):
    g = st['g']
    x = [xr(0), xr(1), xr(2), xr(3)] + [uc.reg_read(UC_ARM64_REG_X4 + i) for i in range(4)]
    w = [v & 0xffffffff for v in x]
    if addr in MEMCPY:
        uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
        return ret()
    if addr in DIRECT: n = DIRECT[addr]
    elif addr < STUB2 + 0x400:
        r, vf = rd(D + STUBW, 'II')
        uc.mem_write(x[3], bytes(uc.mem_read(D + STUBRECS, 0x38 * 4)))
        vfp, = rd(D + MODEL + 0x50, 'Q')
        near = rd(vfp + 0x12, 'H')[0] if vfp else 0
        if vfp: uc.mem_write(vfp + 0x12, struct.pack('<H', vf & 0xffff))
        lg('views', [(addr - STUB2) // 8, x[0], x[1], w[2], x[4], w[5], w[6], w[7], near], r)
        return ret(r)
    else: n = NAMES[(addr - STUB2 - 0x400) // 8]
    if n == 'build': lg(n, [x[0], x[1]]); return ret()
    if n == 'slot': lg(n, [x[0], x[1], w[2], w[3], w[4], w[5]]); return ret()
    if n == 'haslist':
        r = g.choice([0, 1, 1, 2, 3]); lg(n, [x[0]], r); return ret(r)
    if n in ('invoke', 'listen'):
        k, = rd(x[1], 'I'); m, i, u18 = rd(x[1] + 8, 'QQQ'); u20, = rd(x[1] + 0x20, 'I')
        assert rd(x[1] + 0x28, 'QQQQ') == (0, 0, 0, 0) and u18 == 0
        lg(n, [x[0], k, m, i, u20]); return ret()
    if n == 'step':
        h, = rd(x[0] + 0x12, 'H'); new = h ^ (g.getrandbits(16) & 0x300)
        uc.mem_write(x[0] + 0x12, struct.pack('<H', new))
        lg(n, [x[0], x[1], w[2], w[3], x[4], w[5]], 0, (new, 0)); return ret()
    if n in ('spheres', 'pre'): lg(n, [x[0]] + ([x[1]] if n == 'pre' else [])); return ret()
    if n == 'defget':
        r, = rd(D + SHPTR + 8 * (w[1] & 3), 'Q'); lg(n, [x[0], w[1]], r); return ret(r)
    if n == 'scale':
        s = [fbits(g, 0.2, 3) for _ in range(3)]
        uc.mem_write(x[2], struct.pack('<III', *s))
        lg(n, [x[0], x[1], w[3]], 0, (s[0] | s[1] << 32, s[2])); return ret()
    if n == 'cast':
        r = g.choice([0, D + MODEL]); lg(n, [x[0]], r); return ret(r)
    if n in ('ownstep', 'apply'): lg(n, [x[0]] + ([x[1]] if n == 'apply' else [])); return ret()
    if n == 'animfn':
        r = fbits(g, -9, 9); lg(n, [x[0], sreg(0), sreg(1), sreg(2)], r)
        uc.reg_write(UC_ARM64_REG_S0, r); return ret()
    if n == 'parts':
        r = g.choice([0, 1, 2, 3, 2]); lg(n, [x[0], w[1]], r); return ret(r)
    if n == 'partbox':
        c = [g.uniform(-40, 40) for _ in range(3)]; h = g.uniform(0, 9)
        b = [f32(v - h) for v in c] + [f32(v + h) for v in c]
        uc.mem_write(x[3], struct.pack('<6I', *b))
        lg(n, [x[0], w[1], w[2], b[4] | b[5] << 32], 0, (b[0] | b[1] << 32, b[2] | b[3] << 32)); return ret(1)
    if n == 'sphere':
        s = [fbits(g, -40, 40) for _ in range(3)] + [fbits(g, 0, 12)]
        uc.mem_write(x[1], struct.pack('<4I', *s))
        lg(n, [x[0]], 0, (s[0] | s[1] << 32, s[2] | s[3] << 32)); return ret()
    if n == 'lodtest':
        v, c, l = rd(x[1], 'III'); cam, occ, cv, sl, lo = rd(x[1] + 0x10, 'QQQQQ'); d, = rd(x[1] + 0x58, 'I')
        assert lo == x[1] + 0x58
        r = g.getrandbits(32); lg(n, [x[0], v | c << 32, l, cam, occ, cv, sl, d], r); return ret(r)
    if n == 'password':
        r = g.getrandbits(32); lg(n, [x[0], w[1]], r); return ret(r)
    if n == 'blocks': lg(n, [x[0], x[1], x[2], w[3]]); return ret()
    if n == 'shadow':
        r = g.getrandbits(32); lg(n, [x[0], x[1], rd(D + MODEL + 0xc, 'I')[0]], r); return ret(r)
    if n == 'cube':
        r = g.getrandbits(32); lg(n, [x[0], x[1], w[2] & 1], r); return ret(r)
    raise Exception(n)
uc.hook_add(UC_HOOK_CODE, hook2, begin=STUB2, end=STUB2 + 0xfff)
for a in list(DIRECT) + list(MEMCPY): uc.hook_add(UC_HOOK_CODE, hook2, begin=a, end=a)

DEF = {'step': 0x835b6d70, 'spheres': 0x835b97a0, 'defget': 0x80517340, 'cast': 0x805132f0, 'haslist': 0x800a8770,
       'parts': 0x801e9390, 'sphere': 0x83607630, 'password': 0x800a8780, 'lodtest': 0x836063a0}

def case(rng):
    mem, globs, _, _ = E['case'](rng, 111)
    for o in range(CTX, 0x32000, 0x1000): mem[o:o + 0x1000] = bytes(0x1000)
    sp = 0.02 if rng.random() < 0.05 else 0.0
    def pick(n, p): return DEF[n] if rng.random() < p else stub(n)
    def fl(off, lo, hi): F(mem, off, fbits(rng, lo, hi, sp))
    nviews = rng.choice([1, 2, 3])
    nshapes = rng.choice([0, 1, 2, 3, 4, 4])
    # the model
    put(mem, MODEL, 'Q', D + MVT)
    put(mem, MODEL + 8, 'I', rng.getrandbits(32))
    put(mem, MODEL + 0x10, 'H', rng.getrandbits(16) | 8)
    put(mem, MODEL + 0x12, 'H', (rng.getrandbits(16) & rng.getrandbits(16)) & ~0x40 | (0x40 if rng.random() < 0.2 else 0))
    put(mem, MODEL + 0x14, 'H', rng.getrandbits(16))
    put(mem, MODEL + 0x16, 'BB', rng.getrandbits(8), rng.randint(0, 4))
    put(mem, MODEL + 0x24, 'H', nshapes)
    put(mem, MODEL + 0x30, 'Q', D + LIST)
    put(mem, MODEL + 0x38, 'Q', D + PB)
    useset = rng.random() < 0.45
    put(mem, MODEL + 0x48, 'Q', D + SETO if useset else 0)
    put(mem, MODEL + 0x50, 'Q', D + VFLAGS if rng.random() < 0.8 else 0)
    put(mem, VFLAGS + 0x12, 'H', rng.getrandbits(16))
    put(mem, MODEL + 0x60, 'Q', D + (MODEL + 0x68 if rng.random() < 0.8 else ACC + 0x20))
    for j in range(4):
        fl(MODEL + 0x68 + 4 * j, *((-30, 30) if j < 3 else (0, 9)))
        fl(ACC + 0x20 + 4 * j, *((-30, 30) if j < 3 else (0, 9)))
    put(mem, MODEL + 0x90, 'Q', D + SINKVT)
    put(mem, SINKVT, 'QQQ', stub('invoke') if rng.random() < 0.5 else 0x800ac070, 0, pick('haslist', 0.5))
    put(mem, MODEL + 0x98, 'QQQ', rng.choice([0, D + ACC, D + ACC]), rng.choice([0, stub('listen'), stub('listen')]), 2 * rng.randint(0, 9))
    put(mem, MODEL + 0xf8, 'Q', D + MTXB)
    put(mem, MODEL + 0x100, 'Q', D + ENTRIES)
    put(mem, MODEL + 0x118, 'Q', D + ACC)
    put(mem, MODEL + 0x158, 'Q', D + SHPTR)
    put(mem, MODEL + 0x168, 'Q', D + ANIM if rng.random() < 0.6 else 0)
    for j in range(3): fl(MODEL + 0x2d0 + 4 * j, -9, 9)
    put(mem, MODEL + 0x2fc, 'H', rng.getrandbits(16))
    put(mem, MVT, 'Q', pick('cast', 0.7))
    put(mem, MVT + 0x68, 'Q', stub('scale'))
    put(mem, MVT + 0x1f0, 'Q', pick('defget', 0.7))
    put(mem, MVT + 0x258, 'Q', stub('cube'))
    put(mem, MVT + 0x2a0, 'Q', pick('step', 0.7))
    put(mem, MVT + 0x2a8, 'QQ', stub('blocks'), stub('pre'))
    put(mem, MVT + 0x2e8, 'Q', pick('spheres', 0.8))
    # the pass bits, the caches, the materials and variants (4 materials, 3 views)
    put(mem, PB, 'QQQ', D + CACHES, D + MATS, D + VARS)
    put(mem, PB + 0x18, 'I', rng.getrandbits(32))
    cam = rng.randint(0, 3)
    put(mem, PB + 0x20, 'BBBBB', 3, rng.getrandbits(8) & ~1 | (rng.random() < 0.3), cam, rng.getrandbits(8), rng.getrandbits(8))
    put(mem, PB + 0x2a, 'H', rng.choice([0, 0, rng.getrandbits(16)]))
    put(mem, MODEL + 0x80, 'Q', D + MGR if rng.random() < 0.7 else 0)
    put(mem, MGR, 'Q', D + MGR + 0x10); put(mem, MGR + 0x20, 'Q', stub('shadow'))
    put(mem, PB + 0x2c, 'I', rng.getrandbits(32))
    for m in range(4):
        put(mem, MATS + 0x14 * m, 'I', rng.getrandbits(32))
        put(mem, MATS + 0x14 * m + 0x10, 'BB', rng.getrandbits(8), rng.getrandbits(8) | 1)
        for v in range(3):
            put(mem, VARS + 0xc * (3 * m + v) + 4, 'BBHI', rng.getrandbits(8), rng.getrandbits(8), 0, rng.getrandbits(32))
    # the matrices, the entries with their fshps, the items
    put(mem, MTXB + 0x20, 'Q', D + MTX)
    for m in range(8):
        for c in range(4):
            for r in range(3): fl(MTX + 0x40 * m + 0x10 * c + 4 * r, *((-1.2, 1.2) if c < 3 else (-30, 30)))
            F(mem, MTX + 0x40 * m + 0x10 * c + 12, f32(1.0 if c == 3 else 0.0))
    for i in range(4):
        put(mem, LIST + 2 * i, 'H', rng.randint(0, 3))
        e, s = ENTRIES + 0x70 * i, FSHP + 0x60 * i
        put(mem, e, 'Q', D + s)
        put(mem, e + 0x38, 'Q', D + WSPH + 0x20 * i)
        put(mem, e + 0x40, 'Q', D + WBOX + 0x180 * i)      # 12 boxes
        for j in range(5): fl(WSPH + 0x20 * i + 4 * j, *((-40, 40) if j < 3 else (0, 12)))
        for b in range(12):
            for j in range(3):
                c, h = rng.uniform(-40, 40), rng.uniform(0, 8)
                F(mem, WBOX + 0x180 * i + 0x20 * b + 4 * j, f32(c - h)); F(mem, WBOX + 0x180 * i + 0x20 * b + 0x10 + 4 * j, f32(c + h))
            F(mem, WBOX + 0x180 * i + 0x20 * b + 0xc, f32(1.0)); F(mem, WBOX + 0x180 * i + 0x20 * b + 0x1c, f32(1.0))
        nlod = rng.choice([0, 1, 2, 3, 3])
        put(mem, s + 0x18, 'QQ', D + LODS + 0xe0 * i, D + SPHIDX + 0x10 * i)
        put(mem, s + 0x38, 'QQQ', D + LBOX + 0x150 * i, D + LSPH + 0x40 * i, D + LINKS + 0x40 * i)
        nsph = rng.randint(0, 4)
        put(mem, s + 0x54, 'H', rng.randint(0, 7)); put(mem, s + 0x58, 'HBB', nsph, rng.choice([0, 0, 1, 2]), nlod)
        for l in range(4):
            a = LODS + 0xe0 * i + 0x38 * l
            put(mem, a, 'Q', D + SUBM + 0x20 * (4 * i + l))
            put(mem, a + 0x34, 'H', rng.choice([1, 2, 3, 4, 4]) if l < 3 else 0)
            for k in range(4): put(mem, SUBM + 0x20 * (4 * i + l) + 8 * k, 'II', rng.getrandbits(16), rng.getrandbits(16) | (rng.getrandbits(1) << 31))
        for k in range(4):
            put(mem, SPHIDX + 0x10 * i + 2 * k, 'H', rng.randint(0, 7))
            for j in range(4): fl(LSPH + 0x40 * i + 0x10 * k + 4 * j, *((-9, 9) if j < 3 else (0, 5)))
        for k in range(14):
            for j in range(6): fl(LBOX + 0x150 * i + 0x18 * k + 4 * j, *((-9, 9) if j < 3 else (0, 5)))
        # the linked shapes: 0..2 nodes
        node = 0
        for k in range(rng.choice([0, 0, 1, 2])):
            a, t = LINKN + 0x10 * (2 * i + k), LINKT + 0x40 * (2 * i + k) - 0x50 + 0x50
            put(mem, a, 'QQ', D + LINKT + 4 * (2 * i + k), D + node if node else 0)
            put(mem, LINKT + 4 * (2 * i + k) + 0x50, 'H', rng.randint(0, 3))
            node = a
        put(mem, LINKS + 0x40 * i + 0x640, 'Q', D + node if node else 0)
        it = ITEMS + 0x90 * i
        put(mem, SHPTR + 8 * i, 'Q', D + it)
        put(mem, it, 'QQ', D + IVT, D + MODEL)
        put(mem, it + 0x18, 'HHHHBBH', rng.randint(0, 3), rng.randint(0, 3), 0, rng.getrandbits(16) | 0x30, rng.getrandbits(8), 0, rng.getrandbits(16))
        put(mem, it + 0x54, 'I', rng.getrandbits(32) | (3 if rng.random() < 0.7 else 0))
        put(mem, it + 0x68, 'Q', D + SLOTS + 0x2c0 * i)
        put(mem, SLOTS + 0x2c0 * i + 8, 'Q', D + FSHP + 0x60 * rng.choice([i, i, rng.randint(0, 3)]))
        for k in range(10): put(mem, SLOTS + 0x2c0 * i + 0x38 + 0x40 * k, 'I', rng.getrandbits(32))
        put(mem, it + 0x78, 'QQ', D + RUNS + 0x60 * i if rng.random() < 0.7 else 0, rng.getrandbits(64))
        for v in range(3):
            put(mem, RUNS + 0x60 * i + 0x18 * v, 'Q', D + RUNLISTS + 0x40 * (3 * i + v))
            put(mem, RUNS + 0x60 * i + 0x18 * v + 0x10, 'BB', rng.getrandbits(8), rng.getrandbits(8) | (rng.random() < 0.7))
    put(mem, IVT + 0x30, 'QQQ', pick('parts', 0.6), stub('partbox'), pick('sphere', 0.6))
    put(mem, IVT + 0x50, 'QQQ', pick('lodtest', 0.8), 0, pick('password', 0.6))
    # the animation
    put(mem, ANIM + 8, 'Q', D + MODEL if rng.random() < 0.7 else 0)
    for l in range(3):
        put(mem, ANIM + 0x10 + 0x10 * l, 'i', rng.choice([0, 1, 2, -1]))
        put(mem, ANIM + 0x18 + 0x10 * l, 'Q', D + ANIML + 0x10 * l)
        for k in range(2): put(mem, ANIML + 0x10 * l + 8 * k, 'Q', D + ANIMI + 0x10 * rng.randint(0, 3))
    fl(ANIM + 0x40, -3, 3); put(mem, ANIM + 0x44, 'B', rng.getrandbits(8) | (0x10 if rng.random() < 0.8 else 0))
    for k in range(4):
        put(mem, ANIMI + 0x10 * k, 'QQ', D + AVT, D + ANIMP + 0x20 * k)
        for j in range(4): fl(ANIMP + 0x20 * k + 4 * j, -9, 9)
        put(mem, ANIMP + 0x20 * k + 0x10, 'QQ', stub('animfn'), rng.getrandbits(48))
    put(mem, AVT + 0x18, 'Q', stub('ownstep')); put(mem, AVT + 0x38, 'Q', stub('apply'))
    # the instance set
    n = rng.randint(0, 4)
    put(mem, SETO + 8, 'QQ', D + MODEL, D + INSTP)
    put(mem, SETO + 0x22, 'HHHH', n, rng.randint(0, n) if n else 0, rng.randint(0, n) if n else 0, rng.getrandbits(8))
    for j in range(12): fl(SETO + 0x40 + 4 * j, -3, 3)
    put(mem, SETO + 0x70, 'B', rng.getrandbits(8) & ~0x21 | (0x20 if rng.random() < 0.1 else 0) | (rng.random() < 0.3))
    for j in range(10): fl(SETO + 0x74 + 4 * j, -9, 9)
    # the member layout
    layout = E['MEMBER'] + 0x180
    for k in range(10): put(mem, layout + 4 + 0xc * k, 'I', 0x40 * k)
    put(mem, layout + 0xac, 'I', 0x280)
    for i in range(4):
        a = INST + 0xa0 * i
        put(mem, INSTP + 8 * i, 'Q', D + a)
        put(mem, a + 0x10, 'Q', D + E['LODBUF'] + 0x100 * rng.randint(0, 1))
        put(mem, a + 0x28, 'Q', D + ISPH + 0x10 * i)
        for j in range(4): fl(ISPH + 0x10 * i + 4 * j, *((-50, 50) if j < 3 else (0, 9)))
        put(mem, a + 0x78, 'Q', rng.getrandbits(64) & rng.getrandbits(64) if rng.random() < 0.3 else rng.getrandbits(64))
        put(mem, a + 0x84, 'HHH', rng.randint(0, 2), rng.getrandbits(16) & ~2 | (0x40 if rng.random() < 0.8 else 0) | (2 if rng.random() < 0.3 else 0),
            rng.getrandbits(2) | rng.randint(1, 3) << 2 | rng.getrandbits(16) & 0xfff0)
        put(mem, a + 0x90, 'Q', D + CAPS + 0xa0 * i)
        for j in range(12): fl(a + 0x30 + 4 * j, *((-1.2, 1.2) if j % 4 < 3 else (-30, 30)))
        for j in range(3): fl(a + 0x60 + 4 * j, 0.3, 2)
        live, = struct.unpack_from('<H', mem, a + 0x86)
        if not live & 0x40 and rng.random() < 0.5: put(mem, a + 0x90, 'Q', 0)
        put(mem, CAPS + 0xa0 * i + 0x12, 'H', rng.choice([0, 1, rng.getrandbits(16)]))
    for b in range(2):     # the instance buffers: the elements below the map's end
        a = E['LODBUF'] + 0x100 * b
        put(mem, a + 0x40, 'I', rng.randint(0x300, 0x380)); put(mem, a + 0x88, 'I', 1 << rng.randint(4, 8))
        put(mem, E['LBVT'] + 0x40 * b + 0x28, 'Q', rng.choice([E['DEFAULT_ALIGN'], E['FIELD_ALIGN']]))
        put(mem, a + 0x30, 'Q', rng.choice([D + E['MP_LOD'], D + E['MP_LOD'], 0]))
    for o in range(0x37000, 0x3a000, 8): put(mem, o, 'Q', rng.getrandbits(64))
    # the views with their cameras (0x400 apart) and cull volumes, the lists
    rot, tr = E['rotation'](rng), [rng.uniform(-30, 30) for _ in range(3)]
    for k in range(4):
        c = CAM + 0x3c0 * k
        h, vv = rng.uniform(0.5, 1.2), rng.uniform(0.5, 1.2)
        for j, p in enumerate([(math.cos(h), 0, math.sin(h)), (-math.cos(h), 0, math.sin(h)), (0, math.cos(vv), math.sin(vv)), (0, -math.cos(vv), math.sin(vv))]):
            for e in range(3): F(mem, c + 8 + 16 * j + 4 * e, f32(p[e]))
            fl(c + 8 + 16 * j + 12, -20, 3)
        for r in range(3):
            for e in range(3): F(mem, c + 0xa8 + 16 * r + 4 * e, f32(rot[r][e]))
            F(mem, c + 0xa8 + 16 * r + 12, f32(tr[r]))
        fl(c + 0x1c8, 0.05, 3); fl(c + 0x1e4, 0, 1)
        v = c + 0x290
        for e in range(3): fl(v + 4 * e, -50, -15); fl(v + 0x10 + 4 * e, 15, 50)
        for p in range(6):
            nrm = [rng.gauss(0, 1) for _ in range(3)]; l = math.sqrt(sum(q * q for q in nrm)) or 1
            for e in range(3): F(mem, v + 0x20 + 0x20 * p + 4 * e, f32(nrm[e] / l))
            fl(v + 0x30 + 0x20 * p, -60, 10)
        put(mem, v + 0xe0, 'ii', rng.choice([0, 0, 2, 6]), rng.choice([0, 0, 1]))
    for i in range(3):
        v = VIEWS + 0x830 * i
        put(mem, v, 'HBB', i, rng.getrandbits(8), rng.getrandbits(8) | 1)
        for k in range(28):
            put(mem, v + 0x18 + 8 * k, 'Q', D + CAM + 0x3c0 * (k % 4)); put(mem, v + 0xf8 + 8 * k, 'Q', D + CAM + 0x3c0 * (k % 4) + 0x290)
        for q in range(6):
            put(mem, v + 0x1f8 + 0x100 * q, 'Q', D + LISTE + 0x80 * (6 * i + q)); put(mem, v + 0x1f8 + 0x100 * q + 0xc, 'I', rng.randint(0, 6))
        put(mem, v + 0x818, 'Q', D + E['OCC'] if rng.random() < 0.8 else 0)
    if True:
        st['grid'] = E['occluder'](rng, mem, sp)
        for r in range(3):
            for e in range(3): F(mem, E['OCC'] + 0x328 + 16 * r + 4 * e, f32(rot[r][e]))
            F(mem, E['OCC'] + 0x328 + 16 * r + 12, f32(tr[r] - (30 if r == 2 else 0)))
        put(mem, E['OCC'] + 0x6df, 'B', rng.getrandbits(1))
    # the view loop's records and result
    order = [i for i in range(3) if i < nviews and rng.random() < 0.85]
    for k, i in enumerate(order):
        r = STUBRECS + 0x38 * k
        put(mem, r, 'QQ', D + VIEWS + 0x830 * i, D + PB)
        key = [rng.getrandbits(32) | (0x21 if rng.random() < 0.5 else 0) for _ in range(2)]
        by = rng.getrandbits(32) & 0xff00ffff | rng.choice([0, 0, 1, 2]) << 16
        if rng.random() < 0.5: by |= rng.choice([0x08, 0x50, 0x58, 0x20]) << 24
        put(mem, r + 0x10, 'III', key[0], key[1], by)
        fl(r + 0x1c, -9, 9); fl(r + 0x20, 0, 1); put(mem, r + 0x24, 'I', rng.getrandbits(32))
        c = CACHES + 0x78 * i
        if rng.random() < 0.4: put(mem, c + 0x68, 'IIIB', key[0], key[1], by, rng.getrandbits(8) & ~1)
        else: put(mem, c + 0x68, 'IIIB', rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(8))
    for i in range(3):
        c = CACHES + 0x78 * i
        put(mem, c, 'Q', D + RECS + 0x300 * i)
        for q in range(6):
            put(mem, c + 8 + 0x10 * q, 'QH', D + QARR + 0x40 * (6 * i + q), rng.randint(0, 3))
            for j in range(8): put(mem, QARR + 0x40 * (6 * i + q) + 8 * j, 'Q', D + RECS + 0x18 * rng.randint(0, 30))
    put(mem, STUBW, 'II', rng.choice([0, 1, 7, rng.getrandbits(32)]), rng.choice([0, 1, rng.getrandbits(16)]))
    # the context
    put(mem, CTX + 0x3b2c, 'I', rng.getrandbits(32)); fl(CTX + 0x3b40, 0, 2)
    put(mem, CTX + 0x3b70, 'QQ', D + PL, rng.getrandbits(48)); put(mem, CTX + 0x3bf8, 'I', rng.getrandbits(32))
    put(mem, PL + 8, 'IIQ', rng.randint(0, 6), rng.choice([0, 4, 8]), D + PLE)
    put(mem, CTX + 0x2f08, 'Q', D + CAP); put(mem, CAP + 0x40, 'I', 0)
    put(mem, CTX + 0x30f0, 'Q', D + CTX + 0x1000 if rng.random() < 0.7 else 0)
    put(mem, CTX + 0x2f08, 'Q', D + CTX + 0x2000); put(mem, CTX + 0x2540, 'B', rng.choice([1, 1, 0, 2]))
    put(mem, CTX + 0xd58, 'I', rng.choice([0, 1, 2])); put(mem, CTX + 0xd60, 'Q', D + E['SETS'])
    for c in range(8): fl(CTX + 0xd88 + 8 * c, -0.5, 1.5)
    for s in range(2):
        a = E['SETS'] + 0x15d0 * s
        put(mem, a + 0x1c0, 'QQQQ', 0x83565d60, 0, 0x83565e40, 0)
        put(mem, a + 0x250, 'I', rng.choice([0, 1, 2, 3, 4, 4])); put(mem, a + 0x2b0, 'I', rng.choice([0, 1, 2]))
    for e in range(4): put(mem, E['PLANES'] + 0x628 * e + 0x490, 'I', rng.choice([0, 1, 4, 6, 24]))
    globs = globs + [(0x84e41c78, bytes([rng.random() < 0.95]))]
    args = (D + MODEL, rng.getrandbits(16) | 8, D + VIEWS, nviews, D + CTX, rng.randint(0, 7))
    return mem, globs, args

hits = set()
def cover(uc_, addr, size, ud): hits.add(addr)

def run_case(mem, globs, args, gseed):
    uc.mem_write(D, bytes(mem))
    for a, b in globs: uc.mem_write(a, b)
    st['log'], st['g'] = [], random.Random(gseed)
    for i, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0xc000); uc.reg_write(UC_ARM64_REG_X29, STK + 0xc000); uc.reg_write(UC_ARM64_REG_X30, END)
    uc.emu_start(ENTRY, END, count=3000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return list(st['log']), bytes(uc.mem_read(D, REGION))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    seg = E['segments']
    uc.hook_add(UC_HOOK_CODE, cover, begin=LO, end=HI - 4)
    uc.hook_add(UC_HOOK_CODE, cover, begin=0x800a7f00, end=0x800ad000)
    def segs(v):
        out.write(struct.pack('<I', len(v)))
        for o, b in v: out.write(struct.pack('<II', o, len(b)) + b)
    for c in range(n):
        mem, globs, args = case(rng)
        lg_, after = run_case(mem, globs, args, rng.getrandbits(64))
        out.write(struct.pack('<6Q', *args))
        segs(seg(bytes(mem)))
        out.write(struct.pack('<I', len(lg_)))
        for id_, a, r, o in lg_: out.write(struct.pack('<I12QQ2Q', id_, *a, r, *o))
        segs(seg(bytes(mem), after))
    # the regions of cull_cpu_shapes the test is about (render/cull_cpu_shapes' A, E2 with the runs and the leaves)
    ranges = [(0x8009bb80, 0x8009bdd8), (0x8009c1e8, 0x8009c354), (0x8009c510, 0x8009da08), (0x800a0004, 0x800a1c60),
              (0x800a2784, 0x800a27e8), (0x800a2a88, 0x800a2ba4), (0x800a2bac, 0x800a2c1c), (0x800a2c48, 0x800a2c84),
              (0x800a3508, 0x800a36ec), (0x800a7f00, 0x800a7ff8), (0x800a8000, 0x800a8104), (0x800a8120, 0x800a83e4),
              (0x800a8400, 0x800a8764), (0x800acd20, 0x800acf98)]
    code = [a for lo, hi in ranges for a in range(lo, hi, 4) if struct.unpack_from('<I', img0, a - B)[0] not in (0, 0xd503201f)]
    miss = [a for a in code if a not in hits]
    print('coverage: %d / %d' % (len(code) - len(miss), len(code)), file=sys.stderr)
    runs, txt = [], []
    for a in miss:
        if runs and a <= runs[-1][1] + 8: runs[-1][1] = a
        else: runs.append([a, a])
    print('unreached: ' + (' '.join('%x-%x' % (a, b) for a, b in runs) or 'none'), file=sys.stderr)

if __name__ == '__main__':
    main()
