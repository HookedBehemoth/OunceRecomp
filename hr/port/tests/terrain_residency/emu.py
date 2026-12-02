# Runs the terrain residency and the tera view updates under unicorn and writes the cases for host_libs.cpp:
#   0 f_80a3b380 (request a resource), 1 f_80a3b210 (release one), 2 tera_residency_update 0x80a3b500,
#   3 f_80a3a420 (release all), 4 tera_scene_request_levels 0x80a34640, 5 tera_scene_stream_refresh 0x8019d5e0 with
#   f_8019d870 and its visitors f_8019d9e0 / f_83acd530, 6 f_80a39e90 (the views' descriptors), 7 f_80a3bd70 (the
#   view's refresh, with f_80a3bec0, f_804773e0 and the LOD ranges), 8 tera_view_update 0x80a3bbd0, 9
#   tera_scene_view_update 0x80a3ba20, 10 f_80477250, 11 f_8019d4f0, 12 tera_view_meshes_select 0x80a3abe0.
# Inputs: a random quadtree (1..60 nodes), random resource masks, request counts, descriptors with dependencies, dirty
# words, bitsets, views and flags. Logging stubs: the SDK locks, the stream manager's four entries, tera_view_select
# 0x80a3c1e0, f_83a6abf0, the stages' vfuncs +0x20 / +0x48 / +0x50, the residency filler's two vfuncs (the fill copies
# a prepared bitset), the meshes' run-time cast. Each entry: the arguments and the returned word.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_residency/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, 4 u64 arguments, f32 s0, the region before and after, u32 result, u32 g_84d66840
# after, u32 log count, per entry u32 id, 6 u64 arguments, u64 result.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x20000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, SYS, STREAMS = D, D + 0x4000, D + 0x5000
NODES, RPTRS, RES, DESCS, DPTRS, TABLE = D + 0x9000, D + 0xa800, D + 0xb800, D + 0x10000, D + 0x11000, D + 0x11100
VIEWS, ENTRIES, STAGES, SPTRS = D + 0x12000, D + 0x14000, D + 0x15000, D + 0x15800
RESID, BITS, LISTS, IDS, PREP, EYE = D + 0x16000, D + 0x17000, D + 0x18000, D + 0x18800, D + 0x19000, D + 0x19400
DIRTY, DLEV, DWORDS, LOADS, MESHES, VT, PATCH = (D + 0x19500, D + 0x19540, D + 0x19600, D + 0x1a000, D + 0x1b000,
                                                       D + 0x1c000, D + 0x1c800)
STAGEVT, FILLVT, MESHVT = VT, VT + 0x100, VT + 0x200

FNS = {0: 0x80a3b380, 1: 0x80a3b210, 2: 0x80a3b500, 3: 0x80a3a420, 4: 0x80a34640, 5: 0x8019d5e0, 6: 0x80a39e90,
       7: 0x80a3bd70, 8: 0x80a3bbd0, 9: 0x80a3ba20, 10: 0x80477250, 11: 0x8019d4f0, 12: 0x80a3abe0}
RANGES = ((0x80a3a1f0, 0x80a3bfb8), (0x80a3bfc0, 0x80a3c1e0), (0x80a34640, 0x80a34820), (0x8019d4f0, 0x8019db80),
          (0x80477250, 0x80477480), (0x80a39e90, 0x80a39fec), (0x83acd530, 0x83acd540), (0x83ab6960, 0x83ab6970))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in RANGES:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0xff)
guard = struct.unpack_from('<Q', img, 0x84cd8ff8 - B)[0]
img[guard - B] = 1
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [getattr(__import__('unicorn.arm64_const', fromlist=['x']), 'UC_ARM64_REG_X%d' % i) for i in range(31)]
state = {}
hits = set()

# id: address, argument widths (0: none, 4: w, 8: x, 1: bit 0)
T = {1: (0x83c62460, (8,)), 2: (0x83c62470, (8,)), 3: (0x83c61f40, (8,)), 4: (0x83c61f50, (8,)),
     5: (0x83ac8310, (8, 8, 8, 9, 1)), 6: (0x80b2e5f0, (8, 8, 8, 9)), 7: (0x83ac75e0, (8, 8, 8, 9, 4, 1)),
     8: (0x80b61a40, (8, 8, 8, 9, 4, 1)), 9: (0x80a3c1e0, (8, 8, 8)), 10: (0x83a6abf0, (8, 8)),
     11: (STUB + 0x10, (8,)), 12: (STUB + 0x14, (8,)), 13: (STUB + 0x18, (8, 8, 4)), 14: (STUB + 0x1c, (8, 8, 8, 8)),
     15: (STUB + 0x20, (8,)), 16: (STUB + 0x24, (8,))}

def stub(uc, addr, size, k):
    rng = state['rng']
    args = []
    for i, w in enumerate(T[k][1]):
        v = uc.reg_read(X[i])
        if w == 4: v &= 0xffffffff
        elif w == 1: v &= 1
        elif w == 9: v = uc.mem_read(v, 1)[0]          # (a kind, by reference)
        args.append(v)
    r = 0
    if k in (6, 7, 8): r = rng.choice((0, 1, 1, 4, 9))
    elif k == 5: r = 1
    elif k == 11: r = args[0] + 0x18
    elif k == 13: r = rng.randrange(0, 0x30)
    elif k == 14: uc.mem_write(args[1], bytes(uc.mem_read(PREP, 0x20)))
    elif k == 15: r = rng.random() < 0.8
    elif k == 16: r = rng.choice((0, args[0], args[0] + 8))
    state['log'].append((k, (args + [0] * 6)[:6], int(r)))
    if k not in (1, 2, 3, 4, 9, 10, 12, 14): uc.reg_write(X[0], int(r))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

for k, (a, _) in T.items(): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)

def mem_stub(uc, addr, size, ud):
    d, s, n = (uc.reg_read(X[i]) for i in range(3))
    uc.mem_write(d, bytes(uc.mem_read(s, n)) if addr == 0x83c62370 else bytes([s & 0xff]) * n)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (0x83c62360, 0x83c62370): uc.hook_add(UC_HOOK_CODE, mem_stub, begin=a, end=a)
for lo, hi in RANGES: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def build(rng):
    m = bytearray(RSIZE)
    def put(fmt, a, *v): struct.pack_into('<' + fmt, m, a - D, *v)
    nn = rng.choice((1, 2, 5, 20, 60))
    nd = rng.choice((0, 1, 3, 6, 8))
    put('I', SCENE, rng.getrandbits(32) | (rng.choice((0, 0xf))))
    for bit in (0, 1, 2, 3):
        if rng.random() < 0.8: m[0] |= 1 << bit
    if rng.random() < 0.5: m[1] &= ~4 & 0xff
    maxl = rng.randrange(16)
    m[7] = maxl
    put('Q', SCENE + 8, NODES if rng.random() < 0.95 else 0)
    for o in (0x18, 0x1c, 0x20, 0x24, 0x30, 0x38, 0x3c, 0x40): put('f', SCENE + o, rng.uniform(-50, 50))
    put('f', SCENE + 0x20, 2.0 ** rng.randrange(8)), put('f', SCENE + 0x24, 1000.0)
    tn = rng.choice((nn, nn, max(nn - 1, 1)))
    put('iiQ', SCENE + 0x50, tn, 0, TABLE)
    put('Q', SCENE + 0x70, DIRTY)
    put('iiQ', SCENE + 0x80, nd, 0, DPTRS)
    put('B', SCENE + 0x1e21, rng.randrange(2))
    nv = rng.choice((0, 1, 2, 3)) if rng.random() < 0.8 else 1
    put('iiQ', SCENE + 0x1e28, max(nv, 1) if state['kind'] == 9 else nv, 0, ENTRIES)
    put('H', SCENE + 0x1e48 + 2 * maxl, nn)
    # the tree: node i's parent is an earlier one
    kids = [[None] * 4 for _ in range(nn)]
    for i in range(nn):
        a = NODES + 0x58 * i
        m[a - D:a - D + 0x58] = bytes(0x58)
        par, slot = None, rng.randrange(5)
        if i:
            while True:
                par, slot = rng.randrange(i), rng.randrange(4)
                if kids[par][slot] is None: break
            kids[par][slot] = i
        mask = rng.getrandbits(8) & rng.choice((0xff, 0x3f)) & ~(rng.choice((0, 0xff)) if rng.random() < 0.1 else 0)
        put('BBHIII', a, (slot << 4) | rng.randrange(16) | (rng.getrandbits(1) << 7), 0, i, rng.getrandbits(32), 0, mask)
        put('Q', a + 0x10, RPTRS + 0x48 * i if 0x48 * i + 0x48 < 0x1000 else RPTRS)
        put('Q', a + 0x18, 0 if par is None else NODES + 0x58 * par)
    for i in range(nn):
        for c in range(4): put('Q', NODES + 0x58 * i + 0x20 + 8 * c, 0 if kids[i][c] is None else NODES + 0x58 * kids[i][c])
        put('Q', TABLE + 8 * i, NODES + 0x58 * i)
    nr = 0x1000 // 8
    for j in range(nr):
        put('Q', RPTRS + 8 * j, 0 if rng.random() < 0.1 else RES + 0x20 * rng.randrange(0x200))
    for j in range(0x200):
        put('II', RES + 0x20 * j + 0x14, (rng.choice((0, 0, 1, 2, 5)) << 16) | rng.getrandbits(16) if rng.random() < 0.9 else rng.getrandbits(32), rng.choice((0, 1)))
    for j in range(8):
        a = DESCS + 0x1d0 * j
        put('BBHBBHH', a, rng.choice((0, 1, 8, j)), j, 256, 2, 0x14, rng.getrandbits(16), rng.getrandbits(16) & ~0x3000)
        # (dependencies point to lower slots, so a chain ends)
        if j and rng.random() < 0.6:
            put('H', a + 8, (rng.getrandbits(12) & 0xfff) | (rng.randrange(4) << 12) | (rng.getrandbits(2) << 14))
            put('BBB', a + 0xd, *(rng.randrange(j) for _ in range(3)))
        put('Q', DPTRS + 8 * j, a)
    # the dirty set: 2 or 3 levels
    sizes = rng.choice(((1, 32), (1, 1, 32), (2, 30)))
    put('iiQ', DIRTY + 8, len(sizes), 0, DLEV)
    w = DWORDS
    for l, n in enumerate(sizes):
        put('iiQ', DLEV + 0x10 * l, n, 0, w)
        for j in range(n):
            put('I', w + 4 * j, rng.getrandbits(32) & rng.getrandbits(32) & rng.choice((0, 0xffffffff)) if l == len(sizes) - 1 else rng.choice((0, 0xffffffff, rng.getrandbits(32))))
        w += 0x100
    if state['kind'] in (5, 11):                             # (the visited indices must name nodes and descriptors)
        put('i', SCENE + 0x80, 8)
        for j in range(8, 16): put('Q', DPTRS + 8 * j, DESCS + 0x1d0 * ((j - 8) ^ 1))
    # the system, its streams, the loads
    put('QQ', SYS + 0x78, PATCH, STREAMS), put('I', SYS + 0x200, rng.random() < 0.2)
    put('I', SYS + 0xaa8, rng.getrandbits(32) | rng.choice((0, 0xc, 0x60, 0x6c)))
    if rng.random() < 0.7: m[SYS - D + 0xaa8] &= 0xfe
    nl = rng.randrange(4)
    nodes = [STREAMS + 0x3120] + [LOADS + 0x100 * j + 0x80 for j in range(nl)]
    for j, a in enumerate(nodes):
        put('QQ', a, nodes[j - 1], nodes[(j + 1) % len(nodes)])
        if j:
            put('I', a - 0x80 + 0x38, rng.choice((0x54657261, 0x54657261, 5)))
            put('Q', a - 0x80 + 0xa0, rng.choice((SCENE, SCENE, D + 8)))
    put('Ii', STREAMS + 0x3130, nl, 0x80)
    for j in range(6):
        put('Q', PATCH + 0x38 + 8 * j, MESHES + 0x40 * j)
    put('QQ', PATCH + 0x70, MESHES + 0x300, MESHES + 0x340)
    for j in range(10): put('Q', PATCH + 0x120 + 8 * j, 0 if rng.random() < 0.05 else MESHES + 0x400 + 0x40 * j)
    for j in range(0x40): put('Q', MESHES + 0x40 * j, MESHVT)
    put('Q', MESHVT, STUB + 0x24)
    put('Q', STAGEVT + 0x20, STUB + 0x10), put('QQ', STAGEVT + 0x48, STUB + 0x14, STUB + 0x18)
    put('QQ', FILLVT, STUB + 0x1c, STUB + 0x20)
    # the residencies and the views
    put('3f', EYE, *(rng.uniform(-50, 50) for _ in range(3)))
    ids = [0, 1, 8, 2, 3, 4, 5, 6, 7, 9]
    for j in range(4):
        r, vw, e = RESID + 0x450 * j, VIEWS + 0x600 * j, ENTRIES + 0xf8 * j
        put('QQ', r, BITS + 0x80 * j, BITS + 0x80 * j + 0x40)
        put('II', r + 0x10, rng.choice((0, nn)), 60)
        for o, l, pos in ((0x18, 0x78, 0), (0x38, 0x108, 1), (0x58, 0x198, 2)):
            cnt = rng.randrange(4)
            put('iiQ', r + o, 0x10, cnt, IDS + 0x80 * j + 0x20 * pos)
            for q in range(cnt): put('B', IDS + 0x80 * j + 0x20 * pos + q, rng.choice(ids))
            put('iiQ', r + l, 0x10, 0, LISTS + 0x180 * j + 0x80 * pos)
            put('i', r + l + 4, rng.randrange(0, min(nd, 3) + 1))
            for q in range(3): put('Q', LISTS + 0x180 * j + 0x80 * pos + 8 * q, DESCS + 0x1d0 * rng.randrange(8))
        put('Q', r + 0x228, FILLVT)
        m[r - D + 0x428:r - D + 0x448] = bytes(0x20)
        put('B', r + 0x448, rng.getrandbits(8))
        for q in range(0x10): put('Q', BITS + 0x80 * j + 8 * q, rng.getrandbits(64) & rng.getrandbits(64) & (1 << min(nn, 60)) - 1)
        put('fff', vw, rng.uniform(-5, 5), rng.uniform(-5, 5), 5.0)
        if rng.random() < 0.6:                         # (the origin as the scene has it)
            f = lambda o: struct.unpack_from('<f', m, SCENE - D + o)[0]
            put('fff', vw, f(0x24) * f(0x18) + f(0x30), f(0x24) * f(0x1c) + f(0x38), f(0x24) * f(0x20))
        put('B', vw + 0xc, rng.randrange(7))
        put('B', vw + 0x3a, rng.randrange(2))
        put('f', vw + 0x3c, rng.uniform(0.1, 1)), put('f', vw + 0x44, rng.uniform(1, 3000))
        if rng.random() < 0.5: m[vw - D + 0xd0:vw - D + 0xdc] = m[EYE - D:EYE - D + 12]
        elif rng.random() < 0.5:
            e3 = struct.unpack_from('<3f', m, EYE - D)
            put('3f', vw + 0xd0, *(v + rng.uniform(-1.1, 1.1) for v in e3))
        put('Q', vw + 0xe0, r)
        ns = rng.randrange(4)
        put('iiQ', vw + 0xf0, ns, 0, SPTRS + 0x20 * j)
        for q in range(ns):
            st = STAGES + 0xa0 * (3 * j + q)
            put('Q', SPTRS + 0x20 * j + 8 * q, st), put('Q', st, STAGEVT), put('f', st + 0x18, rng.uniform(1, 500))
        put('Q', vw + 0x120, rng.choice((0, vw + 0x5c0)))
        put('I', vw + 0x5d0, rng.getrandbits(32))
        put('I', vw + 0x558, 5), put('f', vw + 0x55c, rng.choice((1.0, 0.5))), put('I', vw + 0x560, rng.choice((0, 2)))
        put('H', vw + 0x5a0, rng.getrandbits(16) & rng.choice((0xffff, 0x0f, 0x2f, 0x480, 0)))
        put('Q', e + 8, vw), put('I', e + 0x10, rng.getrandbits(32)), put('I', e + 0x14, 9)
        put('f', e + 0x18, rng.choice((1.0, 0.5, 1.005)))
        put('6f', e + 0x1c, *struct.unpack_from('<3f', m, EYE - D), 1, 2, 3)
        put('I', e + 0xc0, rng.choice((0, 1, 1, 2)))
        put('BBBBB', e + 0xc4, rng.randrange(3), rng.choice((0, 1, 1)), rng.randrange(3), rng.randrange(3), 0)
    for q in range(4): put('Q', PREP + 8 * q, rng.getrandbits(64) & (1 << min(nn, 60)) - 1)
    return m, nn, max(nd, 1)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    state['rng'] = rng
    for i in range(n):
        k = i % 13
        state['kind'] = k
        m, nn, nd = build(rng)
        node, desc, resid = NODES + 0x58 * rng.randrange(nn), DESCS + 0x1d0 * rng.randrange(8), RESID + 0x450 * rng.randrange(4)
        view, s0 = VIEWS + 0x600 * rng.randrange(4), rng.choice((1.0, 1.0, 0.5, 1.02))
        x = {0: (SCENE, node, desc, 0), 1: (SCENE, node, desc, 0), 2: (resid, SCENE, EYE, rng.random() < 0.8),
             3: (resid, SCENE, 0, 0), 4: (SCENE, rng.choice((0, 1, 1, 2, 3, 5, 30, 40)), rng.randrange(2), 0),
             5: (SCENE, rng.randrange(2), rng.randrange(2), 0), 6: (SCENE, 0, 0, 0), 7: (view, SCENE, EYE, rng.randrange(2)),
             8: (view, SCENE, EYE, 0), 9: (SCENE, rng.randrange(4), rng.choice((0, 1, 0xffffffff, rng.getrandbits(32))), 0),
             10: (SCENE, rng.randrange(2), 0, 0), 11: (SCENE, 0, 0, 0),
             12: (MESHES + 0xf00, rng.choice((4, 8, 16, 32, 64, 5)), 0, 0)}[k]
        if k == 0 or k == 1: pass
        uc.mem_write(D, bytes(m))
        uc.mem_write(0x84d66840, struct.pack('<I', 0x55))
        state['log'] = []
        for j, v in enumerate(x): uc.reg_write(X[j], int(v))
        uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', s0))[0])
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(FNS[k], END)
        except UcError: print('case %d kind %d pc %x x8 %x x9 %x' % (i, k, uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(X[8]), uc.reg_read(X[9])), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        res = uc.reg_read(X[0]) & 1 if k in (4, 8) else 0
        out.write(struct.pack('<I4Qf', k, *(int(v) for v in x), s0) + bytes(m) + bytes(uc.mem_read(D, RSIZE)))
        out.write(struct.pack('<II', res, struct.unpack('<I', uc.mem_read(0x84d66840, 4))[0]))
        out.write(struct.pack('<I', len(state['log'])))
        for e, a, r in state['log']: out.write(struct.pack('<I6QQ', e, *a, r))
    print('instructions reached: %d' % len(hits), file=sys.stderr)

main()
