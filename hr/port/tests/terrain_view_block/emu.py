# Runs tera_scene_view_refresh 0x80a33ad0 (with f_8353e530) under unicorn and writes the cases for host_libs.cpp.
# Inputs: a random scene, 1..3 view entries with a block of 13 members (random types, packed or padded arrays, in a
# mapped memory block or in none), 0..128 materials (all 128 without allCopies: the engine writes its stack past the
# count there), 0..64 tiles, a writer callback or none. Logging stubs: the block's alignment virtual (0x100, not
# logged), the drawer's run-time cast, the writer, nvnMemoryPoolGetFlags (pool +0x108) and FlushMappedRange.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_view_block/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 view, u32 all copies, the region before and after, u32 log count, per entry u32 id,
# 4 u64 arguments, u64 result.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x12000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, SYS, ENTRIES, VIEWS, UNIT, VPTRS, DESC, DPTRS = (D, D + 0x4000, D + 0x5000, D + 0x5400, D + 0x6800, D + 0x8000,
                                                        D + 0x8100, D + 0x8800)
LAYOUT, MEMBERS, MEMBLK, POOL, VT, WRITER, DATA = (D + 0x8900, D + 0x8920, D + 0x8a00, D + 0x8b00, D + 0x8d00, D + 0x8e00,
                                                  D + 0x9000)
FN, FN_END = 0x80a33ad0, 0x80a34330
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((FN, FN_END), (0x8353e530, 0x8353e57c)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0xff)
img[rd64(0x84cac560) - B] = 1
struct.pack_into('<Q', img, rd64(0x84cad820) - B, STUB + 0x10)
struct.pack_into('<Q', img, rd64(0x84cadbd0) - B, STUB + 0x14)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3]
log, cast, hits = [], [0], set()
x = lambda i: uc.reg_read(X[i])
def back(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def stub(uc, a, size, k):
    if k == 0: uc.reg_write(X[0], struct.unpack('<I', uc.mem_read(x(0) + 0x108, 4))[0] & 0xfffffff)
    elif k == 1: log.append((2, (x(0), x(1), x(2), 0), 0))
    elif k == 2: uc.reg_write(X[0], 0x100)
    elif k == 3:
        log.append((3, (x(0), 0, 0, 0), cast[0])); uc.reg_write(X[0], cast[0])
    elif k == 4: log.append((4, (x(0), x(1), x(2) & 0xffffffff, x(3)), 0))
    back()
for k, off in enumerate((0x10, 0x14, 0x18, 0x1c, 0x20)):
    uc.hook_add(UC_HOOK_CODE, stub, begin=STUB + off, end=STUB + off, user_data=k)
def mem(uc, a, size, ud):
    d, s, n = x(0), x(1), x(2)
    if n: uc.mem_write(d, bytes(uc.mem_read(s, n)) if a == 0x83c62370 else bytes([s & 0xff]) * n)
    back()
for a in (0x83c62360, 0x83c62370): uc.hook_add(UC_HOOK_CODE, mem, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=FN_END - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(fmt, a, *v): struct.pack_into('<' + fmt, m, a - D, *v)
        f = lambda: rng.choice((rng.uniform(-3000, 3000), rng.uniform(-2, 2), 0.0))
        allc, nv = rng.randrange(2), rng.choice((1, 2, 3))
        put('BBBB', SCENE + 4, 0, 0, rng.randrange(2), 0)
        for o in (0x18, 0x1c, 0x20, 0x24, 0x30, 0x34, 0x38, 0x3c, 0x40): put('f', SCENE + o, f())
        put('f', SCENE + 0x2c, rng.uniform(0.5, 16))
        put('Q', SCENE + 0x78, VPTRS)
        have = rng.random() < 0.85
        put('Q', VPTRS, UNIT if have else 0)
        put('Q', UNIT, VT + 0x40), put('Q', VT + 0x40, STUB + 0x1c)
        count = rng.choice((0, 1, 5, 127, 128)) if allc else rng.choice((0, 128))
        put('I', UNIT + 0x568, count)
        for j in range(0x200): put('f', UNIT + 0xa70 + 4 * j, rng.uniform(0, 1))
        cast[0] = UNIT if rng.random() < 0.85 else 0
        nd = rng.randrange(4)
        put('iiQ', SCENE + 0x80, nd, 0, DPTRS)
        for j in range(3):
            put('BBHB', DESC + 0x1d0 * j, rng.choice((0, 1, 8)), j, rng.choice((256, 128)), rng.randrange(8)), put('Q', DPTRS + 8 * j, DESC + 0x1d0 * j)
        put('iiQ', SCENE + 0x1e28, nv, 0, ENTRIES)
        put('Q', SCENE + 0x1e40, WRITER if rng.random() < 0.5 else 0)
        put('Q', WRITER, VT + 0x80), put('Q', VT + 0x80, STUB + 0x20)
        for j in range(128): put('I6f', SCENE + 0x1e68 + 0x1c * j, rng.randrange(64), f(), f(), rng.uniform(0, 1.2), rng.uniform(-2, 8), 0, 0)
        put('ff', SYS + 0xa8, f(), f())
        put('Q', VT + 0x28, STUB + 0x18)
        # the members: offsets first (arrays last), types over the table
        off = 0
        for j in range(13):
            put('IIHBB', MEMBERS + 12 * j, 128 if j >= 10 else 1, off, 4, rng.choice((0, 2, 5, 8, 10)), 0)
            off += 0x810 if j >= 10 else 0x10
        put('QHH', LAYOUT, MEMBERS, 13, 13)
        for j in range(3):
            e, v = ENTRIES + 0xf8 * j, VIEWS + 0x600 * j
            put('Q', e + 8, v), put('I', v + 0x558, rng.choice((0, 1, 2, 64)))
            for q in range(0x100): put('f', v + 0x158 + 4 * q, f())
            b = e + 0x38
            put('Q', b, VT), put('Q', b + 0x10, LAYOUT), put('Q', b + 0x18, DATA)
            poff = rng.choice((0, 0x40, 0x100))
            put('QQQQ', b + 0x20, poff, 0, POOL if rng.random() < 0.7 else 0, MEMBLK)
            put('IIHBB', b + 0x40, rng.choice((0x1900, 0x18f4)), 0, rng.choice((1, 2)), rng.randrange(32), rng.randrange(2) << 3)
        put('Q', MEMBLK + 0x10, POOL)
        put('QI', POOL + 0x100, DATA, 0x80000000 | rng.choice((0, 4, 0x24, 0x21)))
        # (a copy may go out of the region: 2 copies x 2 elements x 0x1a00)
        for j in range(3): m[ENTRIES - D + 0xf8 * j + 0x38 + 0x48] = 1
        vi = rng.randrange(4)
        uc.mem_write(D, bytes(m))
        del log[:]
        for r, v in zip(X, (SCENE, vi, allc)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb(); uc.emu_start(FN, END)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<II', vi, allc) + bytes(m) + bytes(uc.mem_read(D, RSIZE)) + struct.pack('<I', len(log)))
        for k, a, r in log: out.write(struct.pack('<I5Q', k, *a, r))
    print('coverage: %d / %d' % (len(hits), (FN_END - FN) // 4), file=sys.stderr)
main()
