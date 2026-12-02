# Runs the ground height lookup 0x80a3c690 (with the node search f_80a3d180, f_8353c2d0 and tera_cell_split) under
# unicorn and writes the cases for host_libs.cpp. A random quadtree of nodes over -512..512, random textures (R32F or
# u16 level 0 and a bounds level 1), random readiness, last-used node, point and level, deformables over some points.
# Logging stubs: the locks, the material lookup f_83a6b480 (random result), nvnMemoryPoolGetFlags / Invalidate.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_ground_height/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: f32 x, z, u32 level, image level, material, deformables, scene null, the region before, i32
# result, the region after, u32 log count, per entry u32 id, 3 u64 arguments, u64 result.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x10000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, SYS, NODES, RPTR, RES, DATA, DESC, DPTR, TEX, POOL, DEF, OUT, POINT, EXTRA = (
    D, D + 0x3000, D + 0x4000, D + 0x5800, D + 0x6000, D + 0x6400, D + 0x9000, D + 0x9800, D + 0x9900, D + 0xb000,
    D + 0xb800, D + 0xc800, D + 0xc810, D + 0xd000)
FN = 0x80a3c690
FNS = [(FN, 0x80a3d17c), (0x80a3d180, 0x80a3d51c), (0x83a6ce60, 0x83a6cfa0), (0x8353c2d0, 0x8353c390)]
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0x1f)
struct.pack_into('<Q', img, rd64(0x84cad820) - B, STUB + 0x10)
struct.pack_into('<Q', img, 0x84d67398 - B, STUB + 0x14)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5, UC_ARM64_REG_X6]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def stub(uc, a, s, k):
    if k == 10: uc.reg_write(X[0], struct.unpack('<I', uc.mem_read(x(0) + 0x108, 4))[0] & 0xfffffff)
    elif k == 3:
        r = st['rng'].choice((0, 1, 2, 0xffffffff, 0xfffffffe, 0xfffffffd))
        st['log'].append((3, (x(1), x(2), x(3) & 0xffffffff), r)); uc.reg_write(X[0], r)
    elif k == 4: st['log'].append((4, (x(0), x(1), x(2)), 0))
    else: st['log'].append((k, (x(0), 0, 0), 0))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x83a6b480, 4: STUB + 0x14, 10: STUB + 0x10}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
for lo, hi in FNS[:2]: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def image(a, flt, seed):
            put('BBH', a, rng.randrange(2), 2, 0)
            dx, dz = rng.choice((8, 10, 16)), rng.choice((8, 10))
            t = TEX + 0x200 * seed
            stride = 4 if flt else rng.choice((2, 4))
            put('QIHBBHHHHff', a + 8, t, rng.choice((0, 0xffffffc0)), 0x14 if flt else 0x0a, stride, 0, dx, dz, dx - 2, dz - 2, 0.0, rng.choice((0.0, 0.25)))
            put('QIHBBHHHHff', a + 0x28, t + 0x40, 0x40, 0x15, 4, 0, 4, 4, 4, 4, 0.0, 0.0)
        for j in range(0x600 // 4): put('f', TEX + 4 * j, rng.uniform(-0.2, 1.3)) if rng.random() < 0.5 else put('HH', TEX + 4 * j, rng.randrange(0x10000), rng.randrange(0x10000))
        nn = rng.choice((1, 3, 8, 20))
        lv, path, kids, par, slotof = [0] * nn, [0] * nn, [[None] * 4 for _ in range(nn)], [None] * nn, [4] * nn
        for j in range(1, nn):
            while True:
                p, c = rng.randrange(j), rng.randrange(4)
                if kids[p][c] is None and lv[p] < 6: break
            kids[p][c], par[j], slotof[j], lv[j], path[j] = j, p, c, lv[p] + 1, (path[p] << 2) | c
        for j in range(nn):
            a = NODES + 0x58 * j
            mask = rng.choice((1, 3, 3, 0, 1))
            put('BBHIII', a, (slotof[j] << 4) | lv[j] | (0x80 if rng.random() < 0.95 else 0), 0, j, 0, path[j], mask)
            put('QQ', a + 0x10, RPTR + 0x18 * j, 0 if par[j] is None else NODES + 0x58 * par[j])
            for c in range(4): put('Q', a + 0x20 + 8 * c, 0 if kids[j][c] is None else NODES + 0x58 * kids[j][c])
            put('QQ', RPTR + 0x18 * j, 0 if rng.random() < 0.1 else RES + 0x20 * (j % 20), RES + 0x20 * ((j + 1) % 20))
        for j in range(20):
            a, d = RES + 0x20 * j, DATA + 0x700 * (j % 4)
            put('Q', a + 8, d if rng.random() < 0.95 else d)
            put('II', a + 0x14, rng.getrandbits(2) | rng.choice((6, 6, 6, 4, 2)) | rng.choice((0, 0x1000)), rng.choice((0, 1, 3, 0x40000000, 0x3fffffff if rng.random() < 0.05 else 2)))
        for j in range(4):
            d = DATA + 0x700 * j
            image(d + 0x4d8, rng.random() < 0.6, j)
            put('Q', d + 0x2d0, 0x40 * rng.randrange(9) + rng.choice((0, 4))), put('Q', d + 0x2e0, rng.choice((0, POOL)))
            put('Q', d + 0x2f0, 0x80), put('Q', d + 0x300, 0)
            put('Q', d + 0x320, 0x123), put('I', d + 0x32c, 0x77)
        put('I', POOL + 0x108, 0x80000000 | rng.choice((4, 0)))
        put('Q', SCENE + 8, NODES if rng.random() < 0.97 else 0)
        put('Q', SCENE + 0x10, rng.choice((0, NODES + 0x58 * rng.randrange(nn))))
        put('ffff', SCENE + 0x18, rng.choice((0.0, 32.0)), rng.choice((0.0, -16.0)), 64.0, rng.choice((16.0, 1.0)))
        sc = struct.unpack_from('<f', m, 0x24)[0]
        put('fff', SCENE + 0x30, rng.choice((0.0, 5.0)), 0.0, rng.choice((0.0, -3.0)))
        put('ff', SCENE + 0x3c, rng.uniform(-50, 0), rng.uniform(1, 400))
        nd = rng.choice((0, 1, 2, 2, 2))
        put('iiQ', SCENE + 0x80, nd, 0, DPTR)
        for j in range(2): put('Q', DPTR + 8 * j, DESC + 0x1d0 * j), put('BB', DESC + 0x1d0 * j, rng.choice((0, 0, 0, 1)), j)
        half = 32 * sc
        pt = [rng.uniform(-1.0, 1.0) * half * rng.choice((1.2, 0.8, 0.8)) for _ in range(2)]
        pt = list(struct.unpack('<2f', struct.pack('<2f', *pt)))
        put('2f', POINT, *pt)
        # the deformables
        k = rng.randrange(4)
        ns = [SCENE + 0x2d58] + [DEF + 0x400 * j + 0x2f0 for j in range(k)]
        for j, a in enumerate(ns): put('QQ', a, ns[j - 1], ns[(j + 1) % len(ns)])
        put('Ii', SCENE + 0x2d68, k, 0x2f0)
        for j in range(k):
            a = DEF + 0x400 * j
            put('B', a + 0x28, rng.choice((0, 0, 1)))
            w = [rng.uniform(1, 300) for _ in range(4)]
            put('4f', a + 0x50, pt[0] - w[0], pt[1] - w[1], pt[0] + w[2] * rng.choice((1, 1, -0.1)), pt[1] + w[3])
            put('4f', a + 0x60, rng.uniform(-3, 0), rng.uniform(0, 3), 0, 0)
            image(a + 0xa8, rng.random() < 0.5, j)
            put('I', a + 0x294, rng.choice((10, 10, 11, 2, 8)))
        put('I', SYS + 0xaa8, rng.choice((0xc, 0xd, 0xc, 4)) if rng.random() < 0.15 else 0xc)
        put('f', OUT, 123.5)
        lvl, il, mat, dfm, null = rng.randrange(7), rng.choice((0, 0, 1)), rng.randrange(2), rng.randrange(2), rng.random() < 0.02
        uc.mem_write(D, bytes(m))
        st['log'] = []
        for r, v in zip(X, (OUT, POINT, 0 if null else SCENE, lvl, il, mat, dfm)): uc.reg_write(r, int(v))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(FN, END)
        except UcError as e: print('case', i, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), ['%x' % uc.reg_read(UC_ARM64_REG_X0 + k) for k in range(29)], file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<2f5I', *pt, lvl, il, mat, dfm, null) + bytes(m) + struct.pack('<I', x(0) & 0xffffffff) + bytes(uc.mem_read(D, RSIZE)))
        out.write(struct.pack('<I', len(st['log'])))
        for e, a, r in st['log']: out.write(struct.pack('<I4Q', e, *a, r))
    tot = sum((hi - lo) // 4 for lo, hi in FNS[:2])
    print('coverage: %d / %d' % (len(hits), tot), file=sys.stderr)
main()
