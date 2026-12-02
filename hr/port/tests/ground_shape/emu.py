# Runs the engine's terrain shape drawer 0x80435bc0 whole, with its texture bind f_8043cbf0, record block f_8043d290 and
# texture entry f_8043cf20, under unicorn on random stages and writes the cases for host_libs.cpp, which maps the same
# addresses. The mask cache always holds the view's mask (the lookup's other half is mask_cache's test). Stubbed and
# logged: the NVN calls, the meshes' and blocks' overridden virtuals, draw_state_blend and f_80078b10; stubbed only:
# f_83a6b270 (builds a texture's name in a local buffer), memcpy.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/ground_shape/emu.py <cases.bin> [n] [seed]
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
SPANS = [(0x80435bc0, 0x8043cbe4), (0x8043cbf0, 0x8043cf18), (0x8043cf20, 0x8043d288), (0x8043d290, 0x8043d718)]
for lo, hi in SPANS + [(0x83acb680, 0x83acb6bc), (0x83ab97e0, 0x83ab9ac0), (0x8353e5d0, 0x8353e6c0), (0x834bc160, 0x834bc240)]:
    for a in range(lo, hi, 4):
        n = {0xd503233f: 0xd503201f, 0xd503237f: 0xd503201f, 0xd65f0bff: 0xd65f03c0, 0xd65f0fff: 0xd65f03c0,
             0xd50323bf: 0xd503201f, 0xd50323ff: 0xd503201f}.get(struct.unpack_from('<I', img, a - B)[0])
        if n: struct.pack_into('<I', img, a - B, n)
DATA, DSIZE, GL, STK, STUB, STOP = 0x10000000, 0x100000, 0x1c000000, 0x20000000, 0x30000000, 0x30010000
CMD, JOB, DEVICE = GL + 0x3000, GL + 0x4000, 0x7700
(HANDLE, BINDTEX, BINDUBO, BINDSSBO, RESTART, DRAWI, DRAW, DRAWBV, GETADDR, M_DRAW, M_ELEM, M_BEGIN, M_END, M_CELLS,
 B_BIND, B_ALIGN) = [STUB + 0x10 * k for k in range(1, 17)]
def q(a, v): struct.pack_into('<Q', img, a - B, v)
def got(g): return struct.unpack_from('<Q', img, g - B)[0]
PFN = {0x84cadb48: HANDLE, 0x84cadb50: BINDTEX, 0x84cadb38: BINDUBO, 0x84cadb40: BINDSSBO, 0x84cae768: RESTART,
       0x84ca9c48: DRAWI, 0x84ca9c50: DRAW, 0x84cad920: DRAWBV, 0x84ca9c40: GETADDR}
D_MESH = {0x28: got(0x84cd9138), 0x30: got(0x84cd9140), 0x38: got(0x84cd9150), 0x40: got(0x84cd9158), 0x60: got(0x84cd9120)}
D_ALIGN, D_BIND, D_SBIND = got(0x84cb56e0), got(0x84cb56e8), got(0x84cb4fb8)
VT_STAGE = got(0x84cd90f0)
q(0x84ca2dd8, GL + 0x100)                     # the inline-command switch: 0, every NVN call goes through its pointer
for g, f in PFN.items(): q(got(g), f)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff)
uc.mem_write(B, bytes(img))
for a, n in ((DATA, DSIZE), (GL, 0x10000), (STK, 0x100000), (STUB, 0x20000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
def wq(a, v): uc.mem_write(a, struct.pack('<Q', v))
def rq(a): return struct.unpack('<Q', bytes(uc.mem_read(a, 8)))[0]
for g in (0x84ca9c40, 0x84ca9c48): wq(got(g), PFN[g])
uc.mem_write(0x84e97e78, b'\1'); uc.mem_write(got(0x84ca7bf8), b'\1')
VTU = GL + 0x200; wq(VTU, 0x810ab060)         # the unit's and the stage's classes: the casts give the objects
VTS = GL + 0x210; wq(VTS, VT_STAGE)
wq(got(0x84cacc98), GL + 0x1000); wq(GL + 0x1170, DEVICE)
wq(JOB + 0xd8, CMD)
VT_MESH = {}
for k in range(32):
    VT_MESH[k] = GL + 0x5000 + 0x80 * k
    for bit, (off, f) in enumerate(((0x28, M_DRAW), (0x30, M_ELEM), (0x38, M_BEGIN), (0x40, M_END), (0x60, M_CELLS))):
        wq(VT_MESH[k] + off, f if k >> bit & 1 else D_MESH[off])
VT_BLOCK = {}
for k, (al, bi) in enumerate(((D_ALIGN, D_BIND), (D_ALIGN, B_BIND), (B_ALIGN, D_SBIND), (B_ALIGN, D_BIND))):
    VT_BLOCK[k] = GL + 0x8000 + 0x80 * k
    wq(VT_BLOCK[k] + 0x28, al); wq(VT_BLOCK[k] + 0x50, bi)
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7]
W = 0xffffffff
log, reached = [], set()
def add(tag, *a): log.append((tag,) + tuple(v & 0xffffffffffffffff for v in a) + (0,) * (8 - len(a)))
def hook(uc, a, sz, ud):
    x = [uc.reg_read(r) for r in X]
    w = [v & W for v in x]
    r = x[0]
    if a == HANDLE: assert x[0] == DEVICE; r = w[1] | w[2] << 32
    elif a == BINDTEX: add(2, x[0], w[1], w[2], x[3])
    elif a == BINDUBO: add(3, x[0], w[1], w[2], x[3], x[4])
    elif a == BINDSSBO: add(4, x[0], w[1], w[2], x[3], x[4])
    elif a == RESTART: add(5, x[0], w[1] & 1, w[2])
    elif a == DRAWI: add(6, x[0], w[1], w[2], w[3], x[4], w[5], w[6], w[7])
    elif a == DRAW: add(6, x[0], w[1], w[2], w[3], x[4], 0, 0, 1)
    elif a == DRAWBV: add(6, x[0], w[1], w[2], w[3], x[4], w[5], 0, 1)
    elif a == GETADDR: r = rq(x[0])
    elif a == M_DRAW: add(7, x[0], w[2]); r = struct.unpack('<I', bytes(uc.mem_read(x[0] + 0x18, 4)))[0]
    elif a == M_ELEM: add(8, x[0], w[2], w[3], w[4], w[5], w[6]); r = w[3] + 5
    elif a == M_BEGIN: add(9, x[0])
    elif a == M_END: add(10, x[0])
    elif a == M_CELLS: r = 32
    elif a == B_BIND: add(11, x[0], rq(x[1] + 0xd8) if x[1] == JOB else x[1], w[2], w[3], x[4], x[5])
    elif a == B_ALIGN: r = 0x40
    elif a == 0x802a2fc0: add(12, zlib.crc32(bytes(uc.mem_read(x[0], 0x74))), x[1] == JOB)
    elif a == 0x80078b10: add(13, x[0])
    elif a == 0x83c62370: uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
    elif a == 0x83a6b270: pass
    else: raise Exception('call %#x' % a)
    uc.reg_write(UC_ARM64_REG_X0, r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB + 0x10, end=STUB + 0x1ff)
for a in (0x802a2fc0, 0x80078b10, 0x83c62370, 0x83a6b270, 0x83c61cf0, 0x83c61f60, 0x8043d720): uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def new(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top; self.top += n
        assert self.top <= DATA + DSIZE
        return a
mem = bytearray(DSIZE)
def p(f, a, *v): struct.pack_into('<' + f, mem, a - DATA, *v)

NAMES = ['NormalNear', 'NormalMiddle', 'NormalFar', 'ZOnly', 'DegeneracyX', 'DegeneracyY'] * 6 + \
        ['NormalFa', 'Normally', 'ZOnl', 'Degeneracy', 'DegeneracyZ', 'DegeneracyXY', 'Other', 'NormalNeat', 'NormalMid', 'D', 'Deg']
def loc(rng):
    if rng.random() < 0.02: return W
    def s(): return 0xff if rng.random() < 0.25 else rng.randrange(0, 16)
    return s() | s() << 8 | s() << 16 | rng.choice([0xff, 0xff, 0xff, 0xfe, 0xfe, 0xfd, 0xfc, 0xfb, 0xfb, 0x10]) << 24
def half(v): return struct.unpack('<H', struct.pack('<e', v))[0]

def hv(rng):
    r = rng.random()
    # (no half below 2^-14: a placement is a multiple of its level's tile, and the engine's conversion drops those bits)
    return 0 if r < 0.05 else 0x7c00 - 1 if r < 0.06 else half(rng.random())

def make(rng):
    global mem
    mem = bytearray(DSIZE)
    m = Mem()
    classes = []                          # (object, kind): the host gives them its classes
    def block(a, n, size=None):
        kind = rng.choice([0, 0, 0, 0, 1, 1, 2, 2, 3])
        copies, cur = rng.randrange(1, 4), rng.randrange(0, 3)
        align = 0x100 if kind < 2 else 0x40
        size = size or rng.choice([0x100, 0xc0, 0x130])
        stride = (size + align - 1) & ~(align - 1)
        pool = m.new(0x180); mb = m.new(0x40); mapping = m.new(stride * n * (cur + 1) + 0x40, 64)
        off = rng.choice([0, 0x40])
        p('Q', pool + 0x100, mapping); p('Q', mb + 0x10, pool)
        p('Q', a, VT_BLOCK[kind]); p('Q', a + 0x20, off); p('Q', a + 0x38, mb)
        p('IIHB', a + 0x40, size, 0, n, cur << 4 | copies)
        p('Q', a + 0x80, rng.randrange(1, 1 << 20) << 12)
        classes.append((a, 0, kind))
    # the nodes: the root holds every resource
    slots = [rng.randrange(0, 8) for _ in range(9)]
    descs = []
    ids = [0, 8, 1, 20, 21, 22]
    KB = [20, 21, 22]
    present = [i for i in range(6) if rng.random() < 0.85]
    if rng.random() < 0.02: present = []
    order = present[:]; rng.shuffle(order)
    noise = [rng.randrange(30, 99) for _ in range(rng.randrange(0, 3))] if present else []
    desc_of = {}
    for i in range(6):
        a = m.new(0xa0); p('BBHBB', a, ids[i], slots[i], 256, 2, 0); desc_of[i] = a
    gdef = m.new(0xa0); p('BB', gdef, 7, slots[6])
    used = [desc_of[i] if i in present else gdef for i in range(6)]
    nodes = []
    for i in range(rng.randrange(1, 9)):
        a = m.new(0x80)
        mask = 0xff if i == 0 else rng.getrandbits(8) | 1 << slots[0] | 1 << slots[6]
        arr = m.new(8 * bin(mask).count('1'))
        k = 0
        for s in range(8):
            if not mask >> s & 1: continue
            r = m.new(0x20); d = m.new(0xc0)
            p('Q', r + 8, d)
            ready = i == 0 or rng.random() < 0.6 or s == slots[0]
            p('II', r + 0x14, (4 if ready and rng.random() < 0.7 else 0) | rng.choice([0, 0x2000]), (rng.randrange(1, 1 << 30) if ready else rng.choice([0, 1 << 30, 3 << 30])))
            p('Q', d + 0x98, rng.randrange(1, 4000) if rng.random() < 0.95 else 0xffffffffffffffff)
            p('Q', arr + 8 * k, r); k += 1
        p('BBH', a, rng.randrange(0, 12), 0, i); p('I', a + 0xc, mask); p('Q', a + 0x10, arr)
        nodes.append(a)
    for i, a in enumerate(nodes):
        if i:
            parent = rng.randrange(0, i)
            p('Q', a + 0x18, nodes[parent])
            p('I', a + 8, rng.getrandbits(32))
    # the stage
    stage = m.new(0x470)
    nr = rng.choice([0, 1, 3, 8, 14])
    p('Q', stage, VTS); p('I', stage + 0x10, 0x24950135)
    recs = []
    order_i = list(range(nr)); rng.shuffle(order_i)
    def place(a, null=False):
        p('HHfQ', a, hv(rng), hv(rng), rng.choice([1.0, 0.5, 0.25]), 0 if null else rng.choice(nodes))
    for i in range(nr):
        a = m.new(0x80)
        p('HHBB', a, order_i[i], 0, rng.randrange(0, 12), rng.choice([0, 1, 2]) | (4 if rng.random() < 0.4 else 0) | (8 if rng.random() < 0.85 else 0))
        p('3f', a + 8, rng.uniform(-900, 900), rng.uniform(-900, 900), rng.choice([16.0, 32.0, 128.0]))
        place(a + 0x20); place(a + 0x30)
        p('4f', a + 0x48, *[rng.uniform(-50, 50) for _ in range(4)])
        recs.append(a)
    rl = m.new(8 * nr + 8)
    if nr: p('%dQ' % nr, rl, *recs)
    p('iiQ', stage + 0xa0, nr, nr, rl)
    si = list(range(64)); rng.shuffle(si)
    nseam = 0
    for off, sides in ((0xb0, (0, 3)), (0xc0, (1, 2))):
        ns = rng.choice([0, 1, 4, 9]) if nr else 0
        sl = m.new(8 * ns + 8)
        for k in range(ns):
            a = m.new(0x20)
            p('IH', a, rng.choice(sides), si[nseam]); nseam += 1
            p('QQ', a + 8, rng.choice(recs), rng.choice(recs))
            p('Q', sl + 8 * k, a)
        p('iiQ', stage + off, ns, ns, sl)
    cap = nr + 1
    p('i4xQ', stage + 0xf8, cap, m.new(0x60 * cap)); p('i4xQ', stage + 0x108, nseam + 1, m.new(0x10 * (nseam + 1)))
    block(stage + 0x120, nr + 1, 0xc0); block(stage + 0x1a8, 64, 0x130)
    for o in range(0x230, 0x330, 4): p('f', stage + o, rng.uniform(0.01, 4))
    for k in range(3): p('ff', stage + 0x338 + 0x10 * k, rng.uniform(0, 2), rng.uniform(0, 2))
    p('5f', stage + 0x360, *[rng.uniform(0.01, 3) for _ in range(5)]); p('I', stage + 0x374, rng.randrange(0, 4))
    for o in range(0x378, 0x3f8, 4): p('f', stage + o, rng.uniform(0.01, 2))
    nx = rng.choice([0, 2, 5, 5, 5])
    p('I', stage + 0x3f8, nx)
    xl = m.new(0x40)
    for k in range(nx):
        d = used[1 + k]
        if k >= 2 and rng.random() < 0.15: d = m.new(0xa0); p('BB', d, 99, 0xff)
        p('Q', xl + 8 * k, d)
    if rng.random() < 0.9: p('iiQ', stage + 0x430, 5, nx, xl)
    else: p('iiQ', stage + 0x430, 5, 0, xl)
    # the meshes
    ib = m.new(0x48); p('II', ib + 8, rng.randrange(0, 3), rng.randrange(0, 6)); p('I', ib + 0x34, rng.choice([2, 4])); p('Q', ib + 0x38, rng.randrange(1, 1 << 20) << 12)
    def mesh(zero):
        a = m.new(0x38)
        kind = rng.choice([0] * 4 + [rng.getrandbits(5)])
        if not zero: kind &= 3
        p('Q', a, VT_MESH[kind]); p('Q', a + 0x10, ib)
        p('6I', a + 0x18, rng.randrange(0, 900), rng.choice([0, rng.randrange(0, 5000)]), 9, rng.randrange(0, 9000), rng.choice([0] + [rng.randrange(3, 3000)] * 5), 1)
        p('II', a + 0x30, rng.choice([1, 2, 4, 8, 16, 32, 33]), 8)
        classes.append((a, 1, kind))
        return a
    M1, M2 = [mesh(k == 0) for k in range(6)], [mesh(k == 0) for k in range(6)]
    # the view, the scene
    view = m.new(0x5b0)
    other = m.new(0x20); p('Q', other, VTS); p('I', other + 0x10, 5)
    st = [other] * rng.randrange(0, 2) + [stage] + [other] * rng.randrange(0, 2)
    sa = m.new(8 * len(st)); p('%dQ' % len(st), sa, *st)
    p('i4xQ', view + 0xf0, len(st), sa); p('6Q', view + 0x128, *M1)
    p('H', view + 0x5a0, rng.getrandbits(16) & ~0x400 | (0x400 if rng.random() < 0.02 else 0))
    nv = rng.randrange(1, 4); w1 = rng.randrange(0, 4)
    entries = m.new(0xf8 * nv)
    for k in range(nv): p('Q', entries + 0xf8 * k + 8, view); block(entries + 0xf8 * k + 0x38, 1)
    scene = m.new(0x3440)
    p('Q', scene + 8, nodes[0] if rng.random() < 0.98 else 0)
    unit = m.new(0x13b0); ua = m.new(8); p('Q', ua, unit); p('Q', scene + 0x78, ua); p('Q', unit, VTU)
    dl = [desc_of[i] for i in order]
    for k in noise:
        a = m.new(0xa0); p('BB', a, k, 0); dl.insert(rng.randrange(0, len(dl) + 1), a)
    da = m.new(8 * len(dl) + 8); p('%dQ' % len(dl), da, *dl); p('i4xQ', scene + 0x80, len(dl), da)
    p('i4xQ', scene + 0x1e28, nv, entries)
    name = rng.choice(NAMES)
    if name in NAMES[:4] and rng.random() < 0.3: name += rng.choice(['Deformable', 'Deformable', 'Deform', 'XDeformable2', 'abcdefghij', 'xxDeformablf', 'D'])
    plain = 'Deformable' not in name
    settings = m.new(0x30); flags = (1 if plain else 0) | 2
    if rng.random() < 0.1: flags = rng.getrandbits(2)
    p('B', settings + 0x21, flags | rng.getrandbits(6) << 2); p('Q', scene + 0x3438, settings)
    # the shape
    ns = rng.randrange(4, 14)
    tslots = rng.sample(range(32), ns)
    mats = [rng.randrange(0, 40) for _ in range(8)]
    mat = rng.randrange(0, 8)
    mi = mats[mat] if rng.random() < 0.97 else 77
    p('8I', unit + 0x1264, *mats)
    for k in range(8):
        for j in range(9): p('i', unit + 0x1284 + 0x24 * k + 4 * j, rng.choice(tslots + tslots + tslots + [-1, rng.randrange(32)]))
    p('ii', unit + 0x13a4, 0, 1)
    program = m.new(0x310); pres = m.new(0xa0); sid = m.new(0x100)
    p('Q', program, pres); p('Q', pres + 0x90, sid); p('B', program + 0x308, ns)
    for k in range(ns): p('I', program + 8 + 0x18 * k, loc(rng)); p('B', program + 0x18 + 0x18 * k, tslots[k])
    for k in range(32): p('Q', sid + 8 * k, rng.randrange(1, 2000) if rng.random() < 0.95 else 0xffffffffffffffff)
    model = m.new(0x118); shape = m.new(0x70); res = m.new(0x260); fshp = m.new(0x60)
    over = rng.random() < 0.5
    mmats = m.new(0x80) if over else m.new(0x80 * (mi + 1))
    mm = mmats if over else mmats + 0x80 * mi
    if over: oa = m.new(8 * (mi + 1)); p('Q', oa + 8 * mi, mmats); p('Q', model + 0x110, oa)
    else: p('Q', model + 0x108, mmats)
    ta = m.new(0x100); p('Q', mm + 0x50, ta)
    for k in range(32):
        if rng.random() < 0.8:
            t = m.new(0x48); p('Q', ta + 8 * k, t)
            if rng.random() < 0.9: d = m.new(0x98); p('Q', d + 0x90, rng.randrange(1, 4000)); p('Q', t + 0x40, d)
    pss = rng.choice([0, 3, 0, 3, 1, 4, 7, 8]) if 'ZOnly' not in name or rng.random() < 0.1 else 2
    if rng.random() < 0.05: pss = 2
    p('Q', shape + 8, model); p('H', shape + 0x1a, mi); p('Q', shape + 0x68, res)
    p('Q', res + 8, fshp); p('Q', res + 0x30 + 0x40 * pss, program)
    nm = m.new(0x40); p('H', nm, len(name)); mem[nm - DATA + 2:nm - DATA + 2 + len(name)] = name.encode(); p('Q', fshp + 8, nm)
    # the context, the mask cache
    ctx = m.new(0x180)
    mem[ctx - DATA:ctx - DATA + 0x180] = rng.randbytes(0x180)
    camt = m.new(0x20); cams = m.new(0x480 * 2); ci = rng.choice([0, 1, 0xff])
    p('I', camt + 0x10, 2); p('Q', camt + 0x18, cams)
    p('I', cams + 0x46c, 11); p('I', cams + 0x480 + 0x46c, 12)
    vs = rng.randrange(0, 4)
    p('Q', ctx, rng.getrandbits(64) & ~(1 << 28)); p('Q', ctx + 0x18, camt); p('Q', ctx + 0x28, JOB); p('BB', ctx + 0x38, vs, pss); p('B', ctx + 0x63, ci)
    p('i', ctx + 0x50, rng.randrange(0, 1 << 20))
    ne = rng.randrange(1, 6); ce = m.new(0x208 * ne)
    workers = rng.randrange(1, 4); hit = rng.randrange(0, ne)
    for k in range(ne):
        a = ce + 0x208 * k
        for j in range(64): p('Q', a + 8 * j, rng.choice([0x5555555555555555, 0x5555555555555555 | rng.getrandbits(64), rng.getrandbits(64)]))
        p('II', a + 0x200, (12 if ci == 1 else 11) if k == hit else 99, w1 << 16 | vs << 8 | ci if k == hit else 0xffffffff)
    drawable = m.new(0xa8 + 3 * 0x2d0)
    p('Q', drawable + 0x18, scene); p('i4xQ', drawable + 0x90, ne, ce)
    for k in range(3): p('Q', drawable + 0xa8 + 0x2d0 * k + 0x90, rng.randrange(1, 4000) if rng.random() < 0.95 else 0xffffffffffffffff)
    table = m.new(0x10); words = m.new(0x40); locs = m.new(0x10)
    for k in range(8): p('I', words + 4 * k, loc(rng))
    p('Q', table, words)
    if rng.random() < 0.98: p('Q', locs + 8, table)
    args = m.new(0x18); p('3Q', args, ctx, shape, locs if rng.random() < 0.98 else 0)
    # the globals
    G = m.new(0xab0); cfg = m.new(0x260); ov = m.new(0x60)
    p('Q', G + 0x68, cfg); p('B', G + 0x90, 1 if rng.random() < 0.02 else 0); p('I', G + 0xaa8, rng.getrandbits(32) | 0xc if rng.random() < 0.97 else rng.getrandbits(32))
    p('B', cfg + 0x240, workers); p('B', cfg + 0x25c, rng.getrandbits(8) | 1 if rng.random() < 0.97 else 2)
    if rng.random() < 0.5: p('Q', G + 0xa40, ov)
    p('B', ov + 0x10, 1 if rng.random() < 0.04 else 2); p('I', ov + 0x58, 0xfe if rng.random() < 0.96 else 3)
    mgr = m.new(0x1f0); p('6Q', mgr + 0x1b0, *M2); p('B', mgr + 0x1e8, 1 if rng.random() < 0.15 else 0)
    return m, drawable, w1, args, G, mgr, gdef, KB, classes, ctx

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    faults = {}
    done = 0
    while done < n:
        m, drawable, w1, args, G, mgr, gdef, KB, classes, ctx = make(rng)
        top = m.top - DATA
        before = bytes(mem[:top])
        uc.mem_write(DATA, before)
        wq(got(0x84c9f1e8), G); wq(got(0x84ca7c50), mgr); wq(0x84cac5c8, gdef)
        for g, v in zip((0x84ca7c40, 0x84ca7c48, 0x84ca7c38), KB): uc.mem_write(got(g), bytes([v]))
        log.clear()
        for r, v in zip(X, (drawable, w1, args)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        try: uc.emu_start(0x80435bc0, STOP, count=2000000)
        except UcError as e:
            k = '%s at %#x' % (e, uc.reg_read(UC_ARM64_REG_PC)); faults[k] = faults.get(k, 0) + 1
            continue
        after = bytes(uc.mem_read(DATA, top))
        done += 1
        out.write(struct.pack('<I', top))
        runs = [i for i in range(0, top, 256) if any(before[i:i + 256])]
        out.write(struct.pack('<I', len(runs)))
        for i in runs: out.write(struct.pack('<I', i) + before[i:i + 256].ljust(256, b'\0'))
        out.write(struct.pack('<6Q3B5x', drawable, w1, args, G, mgr, gdef, *KB)); out.write(struct.pack('<Q', ctx))
        out.write(struct.pack('<I', len(classes)))
        for c in classes: out.write(struct.pack('<QII', *c))
        out.write(struct.pack('<I', len(log)))
        for l in log: out.write(struct.pack('<9Q', *l))
        runs = [i for i in range(0, top, 256) if before[i:i + 256] != after[i:i + 256]]
        out.write(struct.pack('<I', len(runs)))
        for i in runs: out.write(struct.pack('<I', i) + after[i:i + 256].ljust(256, b'\0'))
    total = [a for lo, hi in SPANS for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    # (the mask cache's other half, mask_cache's test; the casts' static initializers)
    skip = [(0x80436cb4, 0x80436d1c), (0x80436d84, 0x80436ddc), (0x80436e10, 0x80436ee0), (0x80436ef4, 0x80436ffc), (0x80437e38, 0x80437e40)]
    total = [a for a in total if not any(lo <= a < hi for lo, hi in skip)]
    missed = [a for a in total if a not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    print('unreached: ' + ' '.join(hex(x) for x in missed), file=sys.stderr)
    print(f'faults skipped: {faults}', file=sys.stderr)
main()
