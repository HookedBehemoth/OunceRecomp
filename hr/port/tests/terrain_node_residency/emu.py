# Runs the residency fill under unicorn and writes the cases for host.cpp:
#   kind 0: f_808c3880 whole (x0 the functor, whose +8 is the view; x1 the bitset; x2 the scene; x3 the eye), with
#           its recursive f_808c3990; the context block is read at its call (0x808c3958, x0 = sp + 8).
#   kind 1: f_808c3990 whole from a context block in the region (s0 the size, x1 a random node, x2 a centre, w3 a
#           level index in -3..12), so the index >= 1 paths, a negative span and the special floats are reached.
# Inputs: random quadtrees (depth 0..4, children null with some probability, levels = depth in the low nibble and
# random high bits, random ids incl. large ones, random resource masks / slots / null resources and int16 heights),
# random views (spans, the level cap, the vertical clamp byte, +0x40, min size, the range pairs, bias, descriptor id),
# scenes with 0..6 descriptors, the default descriptor g_84eb0920 random, the bitset prefilled with random words, eyes
# and floats with NaN / +-inf / +-0 (none where they would recurse without end: a run over 400000 instructions is
# rejected and regenerated, counted). pacibsp / retab are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_node_residency/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 size, i32 index, u64 node, u8 ctx reached, 0x48 bytes the engine's context,
# 8 bytes the default descriptor, u32 segment count, per segment u32 offset, u32 length, bytes; then u32 bits offset,
# u32 bits length, the engine's bitset after.
import math, random, struct, sys
from unicorn import *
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

def f32(x): return struct.pack('<f', x)

def special(rng, scale=1000.0):
    r = rng.random()
    if r < 0.03: return float('nan')
    if r < 0.05: return math.inf
    if r < 0.07: return -math.inf
    if r < 0.10: return rng.choice((0.0, -0.0))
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

def build(rng, kind):
    mem = bytearray(RSIZE)
    segs = []
    nasty = rng.random() < 0.25          # special floats
    finite = kind == 1 and rng.random() < 0.3   # a negative span: finite inputs, +inf below the range table
    # the tree
    depth = rng.randrange(0, 5)
    pnull = rng.choice((0.0, 0.0, 0.2, 0.5))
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
                r = RES + nres * 0x20 - D
                mem[r:r + 0x20] = bytes(rng.getrandbits(8) for _ in range(0x1c)) + struct.pack(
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
    default = bytes((7, rng.choice((0xff, 0, 1, 2, rng.getrandbits(8))))) + bytes(6)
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
    fl = (lambda sc: special(rng, sc)) if nasty and not finite else (lambda sc: rng.uniform(-sc, sc))
    struct.pack_into('<fff', mem, v, fl(root), fl(root), root if rng.random() < 0.9 else fl(root))
    struct.pack_into('<ff', mem, v + 0x2c, fl(200.0), fl(200.0))
    mem[v + 0x34] = rng.choice((0, 1, 2, 3, 4)) if not finite else rng.choice((0xff, 0xfe, 0xfd))
    mem[v + 0x35] = rng.choice((0, 1, 2, 3, 0x80, 0xff, rng.getrandbits(8)))
    mem[v + 0x36] = rng.choice((depth, depth + 1, 0, rng.randrange(16), 0xff, 0x80))
    mem[v + 0x3a] = rng.choice((0, 1, 1, 2))
    struct.pack_into('<i', mem, v + 0x40, rng.choice((-5, -1, 0, 0, 1, 2, 0x7fffffff, -0x80000000)))
    minsize = rng.choice((root / 16, root / 32, root / 8, 1e-9, -1.0, 0.0, root * 2))
    if nasty and rng.random() < 0.1: minsize = float('nan')
    struct.pack_into('<f', mem, v + 0x48, minsize)
    end = root * rng.choice((1.0, 2.0, 4.0, 8.0))
    def pairs(at, count):
        e = end
        for i in range(count):
            e2 = e * rng.uniform(0.3, 0.7)
            x = rng.random()
            val = e2 if not nasty or finite or x > 0.06 else rng.choice((math.nan, math.inf, -math.inf, -0.0))
            struct.pack_into('<ff', mem, at + 8 * i, e2 * 0.5, val)
            e = e2
    pairs(v + 0x4c, 16)
    struct.pack_into('<f', mem, v + 0xcc, fl(50.0) if rng.random() < 0.5 else 0.0)
    mem[v + 0xe8] = rng.randrange(4)
    segs.append((v, 0x800))
    # the eye
    struct.pack_into('<fff', mem, EYE - D, fl(root), fl(300.0), fl(root))
    # the bitset
    maxid = max(ids)
    bsize = ((maxid >> 6) + 1) * 16
    for j in range(0, bsize, 8):
        struct.pack_into('<Q', mem, BITS - D + j, rng.getrandbits(64) if rng.random() < 0.1 else 0)
    # the direct context
    size = root
    index = 0
    node = NODES
    if kind == 1:
        c = CTX - D
        mem[c:c + 0x48] = bytes(rng.getrandbits(8) for _ in range(0x48))
        desc = DESCS + 8 * rng.randrange(nd) if nd and rng.random() < 0.8 else DEFAULT
        struct.pack_into('<QifQQ', mem, c, BITS, rng.choice((depth, depth + 1, rng.randrange(16), -1)),
                         rng.choice((root / 16, root / 64, 1e-9)) if not (nasty and rng.random() < 0.05) else math.nan,
                         RANGES, desc)
        struct.pack_into('<ff', mem, c + 0x20, fl(200.0), fl(200.0))
        struct.pack_into('<fff', mem, c + 0x28, fl(root), fl(300.0), fl(root))
        struct.pack_into('<ii', mem, c + 0x34, struct.unpack('<b', bytes((mem[v + 0x34],)))[0],
                         rng.choice((0, 1, 2, 3, -1, 7)))
        struct.pack_into('<f', mem, c + 0x40, fl(50.0) if rng.random() < 0.5 else 0.0)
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
        struct.pack_into('<ff', mem, CENTRE - D, fl(root), fl(root))
    segs.append((SCENE - D, 0x100))
    segs.append((FUNCTOR - D, 0x200))   # the functor, eye, context, centre
    segs.append((DLIST - D, 0x100))
    segs.append((BITS - D, bsize))
    return mem, segs, default, size, index, node, bsize

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    rejected = 0
    for k in range(n):
        kind = k % 2
        while True:
            mem, segs, default, size, index, node, bsize = build(rng, kind)
            uc.mem_write(D, bytes(mem))
            uc.mem_write(DEFAULT, default)
            state['ctx'] = None
            if kind == 0:
                ok = run(FILL, [(UC_ARM64_REG_X0, FUNCTOR), (UC_ARM64_REG_X1, BITS), (UC_ARM64_REG_X2, SCENE),
                                (UC_ARM64_REG_X3, EYE)], 0.0)
            else:
                ok = run(MARK, [(UC_ARM64_REG_X0, CTX), (UC_ARM64_REG_X1, node), (UC_ARM64_REG_X2, CENTRE),
                                (UC_ARM64_REG_X3, index & 0xffffffff)], size)
            if ok:
                break
            rejected += 1
        after = bytes(uc.mem_read(D, RSIZE))
        # the engine writes only the bitset in the region
        assert after[:BITS - D] == bytes(mem[:BITS - D]) and after[BITS - D + bsize:] == bytes(mem[BITS - D + bsize:])
        ctx = state['ctx']
        out.write(struct.pack('<IfiQB', kind, size, index, node, ctx is not None))
        out.write(ctx if ctx is not None else bytes(0x48))
        out.write(default)
        out.write(struct.pack('<I', len(segs)))
        for o, l in segs:
            out.write(struct.pack('<II', o, l))
            out.write(bytes(mem[o:o + l]))
        out.write(struct.pack('<II', BITS - D, bsize))
        out.write(after[BITS - D:BITS - D + bsize])
    miss = sorted(RANGE - hits)
    print('rejected (over %d instructions): %d' % (LIMIT, rejected), file=sys.stderr)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
