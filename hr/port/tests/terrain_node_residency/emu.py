# Runs the residency fill under unicorn and writes the cases for host.cpp:
#   kind 0: f_808c3880 whole (x0 the functor, whose +8 is the view; x1 the bitset; x2 the scene; x3 the eye), with
#           its recursive f_808c3990; the context block is read at its call (0x808c3958, x0 = sp + 8).
#   kind 1: f_808c3990 whole from a context block in the region (s0 the size, x1 a random node, x2 a centre, w3 a
#           level index in -3..12), so the index >= 1 paths, a negative span and the special floats are reached.
#           Every 4th case is a fused case: finite inputs (a resource or none, the eye outside the box or inside) for
#           which a float32 model of the distance (Fraction, round to nearest even) gives a different value with the
#           three fmadds unfused; range[i].end is set to the larger of the two, the span to 1, the node's level >= 1
#           and the context's level cap 0, so the fused and the unfused distance mark different ancestors (k 1 / 0).
#           Every 4th case (offset 2) is wild: half of the floats special (NaN with random sign / payload, quiet or
#           signalling, +-inf, +-0, the largest finite), so inf - inf, 0 x inf and NaN operands are reached.
# Special values per float operation of f_808c3990 are counted (an operand NaN, a NaN made from non-NaN operands, an
# inf result) and written with the fused-case check as a text trailer after the cases (host.cpp prints it).
# Inputs: random quadtrees (depth 0..4, children null with some probability, levels = depth in the low nibble and
# random high bits, random ids incl. large ones, random resource masks / slots / null resources and int16 heights),
# random views (spans, the level cap, the vertical clamp byte, +0x40, min size, the range pairs, bias, descriptor id),
# scenes with 0..6 descriptors, the default descriptor g_84eb0920 random, the bitset prefilled with random words, eyes
# and floats with NaN / +-inf / +-0 (none where they would recurse without end: a run over 400000 instructions is
# rejected and regenerated, counted). pacibsp / retab are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_node_residency/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 size, i32 index, u64 node, u8 ctx reached, 0x48 bytes the engine's context,
# 8 bytes the default descriptor, u32 segment count, per segment u32 offset, u32 length, bytes; then u32 bits offset,
# u32 bits length, the engine's bitset after. Then the text trailer.
import math, random, struct, sys
from fractions import Fraction as Fr
from unicorn import *
from unicorn import arm64_const
from unicorn.arm64_const import *

B = 0x80000000
D, RSIZE = 0x10000000, 0x20000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
DEFAULT = 0x84eb0920
FILL, MARK = 0x808c3880, 0x808c3990
FILL_END, MARK_END = 0x808c3984, 0x808c3d38
CALL = 0x808c3958
VIEW, SCENE, FUNCTOR, EYE, CTX, CENTRE = D, D + 0x800, D + 0x900, D + 0x920, D + 0x940, D + 0x9a0
DLIST, DESCS = D + 0xa00, D + 0xa80
NODES, RPTRS, RES = D + 0x1000, D + 0x8000, D + 0xc000
RANGES_LO, RANGES = D + 0x15000, D + 0x15800
BITS = D + 0x18000
FRP, FRES = D + 0xbff0, D + 0x10000          # the fused cases' resource pointer and resource
LIMIT = 400000

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((FILL, FILL_END), (MARK, MARK_END)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, RSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

RANGE = set(range(FILL, FILL_END, 4)) | set(range(MARK, MARK_END, 4))
hits = set()
state = {}

def code(uc, addr, size, ud):
    hits.add(addr)
    if addr == CALL:
        state['ctx'] = bytes(uc.mem_read(uc.reg_read(UC_ARM64_REG_X0), 0x48))

uc.hook_add(UC_HOOK_CODE, code, begin=FILL, end=MARK_END)

def f32(x): return struct.pack('<I', x.u) if isinstance(x, Bits) else struct.pack('<f', x)

def b2f(u): return struct.unpack('<f', struct.pack('<I', u & 0xffffffff))[0]

def nan(rng):
    # NaN bits: sign random, quiet or signalling, a random payload (never the default NaN only)
    q = rng.random() < 0.6
    pay = rng.getrandbits(22) or 1
    return (rng.getrandbits(1) << 31) | 0x7f800000 | (0x400000 if q else 0) | pay

class Bits(float):
    # a float32 given by its bits (f32 packs the bits; struct would quiet a signalling NaN through the double)
    def __new__(cls, u):
        o = float.__new__(cls, b2f(u) if (u & 0x7f800000) != 0x7f800000 or not (u & 0x7fffff) else float('nan'))
        o.u = u
        return o

def special(rng, scale=1000.0, wild=False):
    r = rng.random() * (0.22 if wild else 1.0)
    if r < 0.03: return Bits(nan(rng))
    if r < 0.05: return math.inf
    if r < 0.07: return -math.inf
    if r < 0.10: return rng.choice((0.0, -0.0))
    if r < 0.11: return rng.choice((3.4028234663852886e38, -3.4028234663852886e38))
    return rng.uniform(-scale, scale)

def run(pc, regs, s0):
    for r, v in regs:
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', f32(s0))[0])
    uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=LIMIT)
    return uc.reg_read(UC_ARM64_REG_PC) == END

def putf(mem, off, *vals):
    for j, x in enumerate(vals):
        mem[off + 4 * j:off + 4 * j + 4] = f32(x)

# ---- the special values per float operation of f_808c3990: (name, destination, sources) ----
OPS = {0x808c3a24: ('fsub', 3, (3, 2)), 0x808c3a34: ('fsub', 3, (1, 2)), 0x808c3a3c: ('fmadd', 1, (3, 1, 2)),
       0x808c3a44: ('fmadd', 3, (3, 4, 2)), 0x808c3a50: ('fmul', 5, (0, 5)), 0x808c3a54: ('fsub', 6, (2, 5)),
       0x808c3a58: ('fadd', 2, (5, 2)), 0x808c3a5c: ('fsub', 7, (4, 5)), 0x808c3a60: ('fadd', 4, (5, 4)),
       0x808c3ac8: ('fsub', 3, (4, 16)), 0x808c3acc: ('fsub', 1, (1, 5)), 0x808c3ae0: ('fmul', 3, (3, 3)),
       0x808c3ae4: ('fsub', 2, (6, 7)), 0x808c3ae8: ('fmadd', 1, (1, 1, 3)), 0x808c3aec: ('fmadd', 1, (2, 2, 1)),
       0x808c3af4: ('fsqrt', 1, (1,)), 0x808c3af8: ('fadd', 1, (1, 2)), 0x808c3c30: ('fmul', 8, (0, 9)),
       0x808c3c3c: ('fmul', 10, (8, 0)), 0x808c3c50: ('fadd', 0, (10, 0)), 0x808c3c54: ('fadd', 1, (10, 1)),
       0x808c3c68: ('fmul', 9, (8, 9)), 0x808c3c80: ('fadd', 0, (9, 0)), 0x808c3c84: ('fadd', 1, (10, 1)),
       0x808c3cb0: ('fadd', 0, (10, 0)), 0x808c3cb4: ('fadd', 1, (9, 1)), 0x808c3ce0: ('fadd', 0, (9, 0)),
       0x808c3ce4: ('fadd', 1, (9, 1))}
SREG = [getattr(arm64_const, 'UC_ARM64_REG_S%d' % i) for i in range(32)]
spec = {a: [0, 0, 0] for a in OPS}          # NaN operand, NaN made from non-NaN operands, inf result

def isnan(u): return (u & 0x7fffffff) > 0x7f800000
def sread(r): return uc.reg_read(SREG[r]) & 0xffffffff

def op_hook(uc, addr, size, ud):
    p = state.get('pend')
    if p is not None:
        a, srcs = p
        r = sread(OPS[a][1])
        c = spec[a]
        if any(isnan(x) for x in srcs): c[0] += 1
        elif isnan(r): c[1] += 1
        if (r & 0x7fffffff) == 0x7f800000: c[2] += 1
        state['pend'] = None
    if addr in OPS:
        state['pend'] = (addr, [sread(x) for x in OPS[addr][2]])

uc.hook_add(UC_HOOK_CODE, op_hook, begin=MARK, end=MARK_END)

# ---- a float32 model of f_808c3990's distance for finite inputs (fused or unfused fmadd) ----
def r32(q):
    if q == 0: return 0.0
    sg = -1.0 if q < 0 else 1.0
    a = abs(q)
    e = a.numerator.bit_length() - a.denominator.bit_length()
    while Fr(2) ** e > a: e -= 1
    while Fr(2) ** (e + 1) <= a: e += 1
    if e > 127: return sg * math.inf
    e = max(e, -126)
    sc = Fr(2) ** (23 - e)
    m = a * sc
    fl = m.numerator // m.denominator
    rem = m - fl
    if rem > Fr(1, 2) or (rem == Fr(1, 2) and fl & 1): fl += 1
    v = Fr(fl) / sc
    if v > Fr(2 ** 24 - 1) * Fr(2) ** 104: return sg * math.inf
    return sg * float(v)

def fsub(a, b): return r32(Fr(a) - Fr(b))
def fadd(a, b): return r32(Fr(a) + Fr(b))
def fmul(a, b): return r32(Fr(a) * Fr(b))
def fma(n, m, a, fused): return r32(Fr(n) * Fr(m) + Fr(a)) if fused else r32(Fr(fmul(n, m)) + Fr(a))
def fsqrt(x): return struct.unpack('<f', struct.pack('<f', math.sqrt(x)))[0]
def r(x): return struct.unpack('<f', struct.pack('<f', x))[0]

def model_dist(g, fused):
    rng_ = fsub(g['hi'], g['lo'])
    t0, t1 = g['t']
    ylo, yhi = fma(rng_, t0, g['lo'], fused), fma(rng_, t1, g['lo'], fused)
    half = fmul(g['size'], 0.5)
    cx, cz = g['centre']
    x0, x1, z0, z1 = fsub(cx, half), fadd(half, cx), fsub(cz, half), fadd(half, cz)
    minx, maxx = (x0, x1) if x0 < x1 else (x1, x0)
    miny, maxy = (ylo, yhi) if ylo < yhi else (yhi, ylo)
    minz, maxz = (z0, z1) if z0 < z1 else (z1, z0)
    ex, ey, ez = g['eye']
    qx = maxx if ex > maxx else ex
    qx = minx if ex < minx else qx
    qz = maxz if ez > maxz else ez
    qz = minz if ez < minz else qz
    qy = ey
    if g['vc'] == 1:
        t = maxy if ey > maxy else ey
        qy = miny if ey < miny else t
    dy, dx = fsub(ey, qy), fsub(ex, qx)
    s = fmul(dy, dy)
    dz = fsub(ez, qz)
    s = fma(dx, dx, s, fused)
    s = fma(dz, dz, s, fused)
    return fadd(fsqrt(s), g['bias'])

def fused_geometry(rng):
    for _ in range(100000):
        res = rng.random() < 0.5
        h = (rng.randrange(-0x8000, 0x8000), rng.randrange(-0x8000, 0x8000))
        sc = rng.choice((1.0, 16.0, 300.0, 4000.0))
        g = {'size': r(rng.uniform(0.5, 2 * sc)), 'centre': (r(rng.uniform(-sc, sc)), r(rng.uniform(-sc, sc))),
             'lo': r(rng.uniform(-sc, sc)), 'hi': r(rng.uniform(-sc, sc)),
             't': (h[0] / 16384.0, h[1] / 16384.0) if res else (0.0, 1.0),
             'eye': (r(rng.uniform(-3 * sc, 3 * sc)), r(rng.uniform(-3 * sc, 3 * sc)), r(rng.uniform(-3 * sc, 3 * sc))),
             'vc': rng.choice((0, 1)), 'bias': 0.0 if rng.random() < 0.5 else r(rng.uniform(0, sc)),
             'res': h if res else None}
        df, du = model_dist(g, True), model_dist(g, False)
        if df != du and math.isfinite(df) and math.isfinite(du):
            g['df'], g['du'] = df, du
            return g
    raise RuntimeError('no fused case found')

def build(rng, kind, mode):
    # mode: 'plain', 'wild' (half the floats special) or 'fused' (kind 1, see the header)
    mem = bytearray(RSIZE)
    segs = []
    wild = mode == 'wild'
    fused = mode == 'fused'
    nasty = wild or (mode == 'plain' and rng.random() < 0.25)    # special floats
    finite = kind == 1 and not wild and not fused and rng.random() < 0.3   # a negative span: +inf below the range table
    # the tree
    depth = rng.randrange(2, 5) if fused else rng.randrange(0, 5)
    pnull = 0.0 if fused else rng.choice((0.0, 0.0, 0.2, 0.5))
    nodes = []                           # (level, parent index, child slot)
    def grow(parent, level, slot):
        i = len(nodes)
        nodes.append([level, parent, slot, [None] * 4])
        if level < depth and len(nodes) < 300:
            for c in range(4):
                if rng.random() >= pnull:
                    nodes[i][3][c] = grow(i, level + 1, c)
        return i
    grow(None, 0, 0)
    big = rng.random() < 0.2
    nid = len(nodes)
    ids = rng.sample(range(0x10000 if big else max(nid * 2, 64)), nid)
    rp = RPTRS
    nres = 0
    for i, (level, parent, slot, ch) in enumerate(nodes):
        a = NODES + i * 0x40 - D
        b0 = (level & 0xf) | (rng.getrandbits(4) << 4)
        mask = 0
        for _ in range(rng.choice((0, 1, 2, 3, 6))):
            mask |= 1 << rng.choice((0, 1, 2, 3, 5, 7, 31, rng.randrange(32)))
        cnt = bin(mask).count('1')
        ptrs = []
        for _ in range(cnt):
            if rng.random() < 0.2 or nres >= 512:
                ptrs.append(0)
            else:
                ptrs.append(RES + nres * 0x20)
                r_ = RES + nres * 0x20 - D
                mem[r_:r_ + 0x20] = bytes(rng.getrandbits(8) for _ in range(0x1c)) + struct.pack(
                    '<hh', rng.randrange(-0x8000, 0x8000), rng.randrange(-0x8000, 0x8000))
                nres += 1
        struct.pack_into('<BBHIII', mem, a, b0, rng.getrandbits(8), ids[i], rng.getrandbits(32), rng.getrandbits(32), mask)
        struct.pack_into('<QQ', mem, a + 0x10, rp if cnt else 0, 0 if parent is None else NODES + parent * 0x40)
        for c in range(4):
            struct.pack_into('<Q', mem, a + 0x20 + 8 * c, 0 if ch[c] is None else NODES + ch[c] * 0x40)
        for j, p in enumerate(ptrs):
            struct.pack_into('<Q', mem, rp - D + 8 * j, p)
        rp += 8 * cnt
    segs.append((NODES - D, nid * 0x40))
    if rp > RPTRS: segs.append((RPTRS - D, rp - RPTRS))
    if nres: segs.append((RES - D, nres * 0x20))
    # the descriptors
    nd = rng.randrange(0, 7)
    for j in range(nd):
        struct.pack_into('<Q', mem, DLIST - D + 8 * j, DESCS + 8 * j)
        mem[DESCS - D + 8 * j:DESCS - D + 8 * j + 8] = bytes((rng.randrange(4), rng.choice((0, 1, 2, 3, 7, 31, 0xff,
                                                                                            rng.getrandbits(8))))) + bytes(rng.getrandbits(8) for _ in range(6))
    default = bytes((7, 0 if fused else rng.choice((0xff, 0, 1, 2, rng.getrandbits(8))))) + bytes(6)
    # the scene
    s = SCENE - D
    struct.pack_into('<B', mem, s + 7, rng.choice((depth, depth + 1, rng.randrange(16), 0xff)))
    struct.pack_into('<Q', mem, s + 8, NODES if rng.random() < 0.95 else 0)
    struct.pack_into('<iiQ', mem, s + 0x80, nd, rng.getrandbits(31), DLIST)
    struct.pack_into('<Q', mem, FUNCTOR - D + 8, VIEW)
    # the view
    v = VIEW - D
    mem[v:v + 0x100] = bytes(rng.getrandbits(8) for _ in range(0x100))
    root = rng.choice((1000.0, 512.0, 37.5, 4096.0))
    fl = (lambda sc: special(rng, sc, wild)) if nasty and not finite else (lambda sc: rng.uniform(-sc, sc))
    putf(mem, v, fl(root), fl(root), root if rng.random() < 0.9 else fl(root))
    putf(mem, v + 0x2c, fl(200.0), fl(200.0))
    mem[v + 0x34] = rng.choice((0, 1, 2, 3, 4)) if not finite else rng.choice((0xff, 0xfe, 0xfd))
    mem[v + 0x35] = rng.choice((0, 1, 2, 3, 0x80, 0xff, rng.getrandbits(8)))
    mem[v + 0x36] = rng.choice((depth, depth + 1, 0, rng.randrange(16), 0xff, 0x80))
    mem[v + 0x3a] = rng.choice((0, 1, 1, 2))
    struct.pack_into('<i', mem, v + 0x40, rng.choice((-5, -1, 0, 0, 1, 2, 0x7fffffff, -0x80000000)))
    minsize = rng.choice((root / 16, root / 32, root / 8, 1e-9, -1.0, 0.0, root * 2, 4.4e-7, 3.7e-7))
    if nasty and rng.random() < 0.1: minsize = Bits(nan(rng))
    putf(mem, v + 0x48, minsize)
    end = root * rng.choice((1.0, 2.0, 4.0, 8.0))
    def pairs(at, count):
        e = end
        for i in range(count):
            e2 = e * rng.uniform(0.3, 0.7)
            x = rng.random()
            val = e2 if not nasty or finite or x > (0.3 if wild else 0.06) else rng.choice(
                (Bits(nan(rng)), math.inf, -math.inf, -0.0))
            putf(mem, at + 8 * i, e2 * 0.5, val)
            e = e2
    pairs(v + 0x4c, 16)
    putf(mem, v + 0xcc, fl(50.0) if rng.random() < 0.5 else 0.0)
    mem[v + 0xe8] = rng.randrange(4)
    segs.append((v, 0x800))
    # the eye
    putf(mem, EYE - D, fl(root), fl(300.0), fl(root))
    # the bitset
    maxid = max(ids)
    bsize = ((maxid >> 6) + 1) * 16
    for j in range(0, bsize, 8):
        struct.pack_into('<Q', mem, BITS - D + j, rng.getrandbits(64) if rng.random() < 0.1 and not fused else 0)
    # the direct context
    size = root
    index = 0
    node = NODES
    expect = None
    if kind == 1:
        c = CTX - D
        mem[c:c + 0x48] = bytes(rng.getrandbits(8) for _ in range(0x48))
        desc = DESCS + 8 * rng.randrange(nd) if nd and rng.random() < 0.8 else DEFAULT
        struct.pack_into('<QiIQQ', mem, c, BITS, rng.choice((depth, depth + 1, rng.randrange(16), -1)), 0, RANGES, desc)
        putf(mem, c + 0xc, rng.choice((root / 16, root / 64, 1e-9)) if not (nasty and rng.random() < 0.05)
             else Bits(nan(rng)))
        putf(mem, c + 0x20, fl(200.0), fl(200.0))
        putf(mem, c + 0x28, fl(root), fl(300.0), fl(root))
        struct.pack_into('<ii', mem, c + 0x34, struct.unpack('<b', bytes((mem[v + 0x34],)))[0],
                         rng.choice((0, 1, 2, 3, -1, 7)))
        putf(mem, c + 0x40, fl(50.0) if rng.random() < 0.5 else 0.0)
        mem[c + 0x44] = rng.choice((0, 1, 1, 2))
        lo = RANGES_LO - D
        mem[lo:lo + 0x800] = f32(math.inf) * 0x200
        pairs(RANGES - D, 0x100)
        segs.append((c, 0x48))
        segs.append((lo, 0x1000))
        i = rng.randrange(nid)
        node = NODES + i * 0x40
        size = root / (1 << nodes[i][0]) if rng.random() < 0.8 else fl(root)
        index = rng.randrange(-3, 13)
        putf(mem, CENTRE - D, fl(root), fl(root))
        if fused:
            g = fused_geometry(rng)
            i = rng.choice([j for j in range(nid) if nodes[j][0] >= 1])
            node = NODES + i * 0x40
            level = nodes[i][0]
            index = rng.randrange(1, level + 1)
            size = g['size']
            struct.pack_into('<QiIQQ', mem, c, BITS, 0, 0, RANGES, DEFAULT)
            putf(mem, c + 0xc, 1e-9)
            putf(mem, c + 0x20, g['lo'], g['hi'])
            putf(mem, c + 0x28, *g['eye'])
            struct.pack_into('<ii', mem, c + 0x34, 1, 0)
            putf(mem, c + 0x40, g['bias'])
            mem[c + 0x44] = g['vc']
            putf(mem, CENTRE - D, *g['centre'])
            e = max(g['df'], g['du'])
            putf(mem, RANGES - D + 8 * (index - 1) + 4, e * 4 + 1000)       # range[i - 1].end: not exceeded
            putf(mem, RANGES - D + 8 * index + 4, e)                        # range[i].end: d < e for the smaller
            a = node - D
            if g['res'] is not None:
                struct.pack_into('<IQ', mem, a + 0xc, 1, FRP)
                struct.pack_into('<Q', mem, FRP - D, FRES)
                mem[FRES - D:FRES - D + 0x1c] = bytes(rng.getrandbits(8) for _ in range(0x1c))
                struct.pack_into('<hh', mem, FRES - D + 0x1c, *g['res'])
                segs.append((FRP - D, 8))
                segs.append((FRES - D, 0x20))
            else:
                struct.pack_into('<I', mem, a + 0xc, 0)
            # word 0: the ancestor level - k up (index i: a0 = 1 - (i - level + k)); k = 1 when the engine's (fused)
            # distance is below e
            kf = 1 if g['df'] < e else 0
            def anc(j, up):
                for _ in range(up): j = nodes[j][1]
                return ids[j]
            up = lambda k: min(max(1 - (index - level + k), 0), level)
            expect = (anc(i, up(kf)), anc(i, up(1 - kf)))
    segs.append((SCENE - D, 0x100))
    segs.append((FUNCTOR - D, 0x200))   # the functor, eye, context, centre
    segs.append((DLIST - D, 0x100))
    segs.append((BITS - D, bsize))
    return mem, segs, default, size, index, node, bsize, expect

def bit0(after, ident):
    o = BITS - D + ((ident >> 2) & 0x3ff0)
    return (struct.unpack_from('<Q', after, o)[0] >> (ident & 63)) & 1

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    rejected = 0
    nfused = agree = 0
    for k in range(n):
        q = k % 4
        kind = (0, 1, (k >> 2) & 1, 1)[q]
        mode = ('plain', 'plain', 'wild', 'fused')[q]
        while True:
            mem, segs, default, size, index, node, bsize, expect = build(rng, kind, mode)
            uc.mem_write(D, bytes(mem))
            uc.mem_write(DEFAULT, default)
            state['ctx'] = None
            state['pend'] = None
            if kind == 0:
                ok = run(FILL, [(UC_ARM64_REG_X0, FUNCTOR), (UC_ARM64_REG_X1, BITS), (UC_ARM64_REG_X2, SCENE),
                                (UC_ARM64_REG_X3, EYE)], 0.0)
            else:
                ok = run(MARK, [(UC_ARM64_REG_X0, CTX), (UC_ARM64_REG_X1, node), (UC_ARM64_REG_X2, CENTRE),
                                (UC_ARM64_REG_X3, index & 0xffffffff)], size)
            if ok:
                break
            assert mode != 'fused'
            rejected += 1
        after = bytes(uc.mem_read(D, RSIZE))
        # the engine writes only the bitset in the region
        assert after[:BITS - D] == bytes(mem[:BITS - D]) and after[BITS - D + bsize:] == bytes(mem[BITS - D + bsize:])
        if expect is not None:
            nfused += 1
            agree += bit0(after, expect[0]) == 1 and bit0(after, expect[1]) == 0
        ctx = state['ctx']
        out.write(struct.pack('<I', kind) + f32(size) + struct.pack('<iQB', index, node, ctx is not None))
        out.write(ctx if ctx is not None else bytes(0x48))
        out.write(default)
        out.write(struct.pack('<I', len(segs)))
        for o, l in segs:
            out.write(struct.pack('<II', o, l))
            out.write(bytes(mem[o:o + l]))
        out.write(struct.pack('<II', BITS - D, bsize))
        out.write(after[BITS - D:BITS - D + bsize])
    miss = sorted(RANGE - hits)
    assert agree == nfused
    summary = ('emu: rejected (over %d instructions) %d; fused cases %d, the float32 model (fused) agrees with the '
               'engine in %d\n' % (LIMIT, rejected, nfused, agree))
    summary += 'specials (NaN operand / NaN made / inf out): ' + ', '.join(
        '%x %s %d/%d/%d' % (a & 0xffff, OPS[a][0], *spec[a]) for a in sorted(OPS)) + '\n'
    sys.stderr.write(summary)
    out.write(summary.encode())              # the trailer: host.cpp prints it
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
