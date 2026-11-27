# Runs the engine's vfx_gsys_eset_cull 0x82bf1020 (whole, the inlined occluder test included; PAC patched) under
# unicorn and writes each case with the engine's result for host.cpp, which runs hr/port/vfx/gsys_cull.cpp (with
# cull/occluder_sphere.cpp) on the same bytes (mapped at the same addresses) and compares. cull_occluder_rect_mode1 /
# mode2 are patched to ret and logged; they write a random rectangle, replayed by the host. *g_84e41668 and
# *g_84eb3030 point into the region. uc.ctl_flush_tb() before every run; the stop pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_gsys_cull/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region DATA..+SIZE, u32 x1 / x2 present bits; u32 events (u32 len, words); u32 result.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END = 0x80000000, 0x82bf1020, 0x82bf15b0
MODE1, MODE2 = 0x834bc250, 0x834bc460
DATA, SIZE, STK, END = 0x10000000, 0x8000, 0x400000, 0x500000
# The layout (offsets from DATA); host.cpp uses the same
ESET, EI, CB, GS, M_F, REC_F, SUB_F, E, O, DCELLS, LEVELS, PCELLS = (0x0000, 0x400, 0x500, 0x600, 0x700, 0x720, 0x2000,
                                                                    0x3000, 0x4000, 0x5000, 0x5400, 0x5500)
DEFF, GSYSF, RADP, CENP, STATEF = 0x5f00, 0x5f80, 0x5f10, 0x5f20, 0x5f40
V = O - 0x608
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for a in (MODE1, MODE2): struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84e41668 - B, DATA + GSYSF - 0x300)
struct.pack_into('<Q', img, 0x84eb3030 - B, DATA + DEFF - 0x13c)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
R = lambda x: uc.reg_read(x)
def hook(uc, addr, size, ud):
    rng = st['rng']
    assert R(UC_ARM64_REG_X0) == DATA + V + 0xba8
    x1, x2 = R(UC_ARM64_REG_X1), R(UC_ARM64_REG_X2)
    v = struct.unpack('<3I', uc.mem_read(x2, 12))
    nx, ny = st['grid']
    x0 = rng.randrange(nx); y0 = rng.randrange(ny)
    rect = (x0, y0, rng.randrange(x0, nx) if rng.random() < 0.9 else x0 - 1, rng.randrange(y0, ny))
    uc.mem_write(x1, struct.pack('<4i', *rect))
    if addr == MODE1: st['ev'].append((1,) + v + tuple(x & 0xffffffff for x in rect))
    else:
        rr = struct.unpack('<3I', uc.mem_read(R(UC_ARM64_REG_X3), 12))
        st['ev'].append((2,) + v + rr + tuple(x & 0xffffffff for x in rect))
for a in (MODE1, MODE2): uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
COV = set(range(FN, FN_END, 4)); hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

SPECIAL = [0.0, -0.0, math.inf, -math.inf, math.nan, 1e-30, -1e30]
def make(rng):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    def f(off, v): struct.pack_into('<f', d, off, v)
    def rf(lo=-10.0, hi=10.0): return rng.choice(SPECIAL) if rng.random() < 0.04 else rng.uniform(lo, hi)
    def q(off, v): struct.pack_into('<Q', d, off, v)
    def w(off, v): struct.pack_into('<I', d, off, v & 0xffffffff)
    def p(off, v, null=0.0): q(off, 0 if rng.random() < null else DATA + v)
    # eset
    d[ESET + 0xb0] = rng.choice([1, 1, 1, 0, 2]); d[ESET + 0xb4] = rng.choice([1] * 12 + [0])
    p(ESET + 0x108, RADP, 0.2); f(RADP, rng.choice([0.0, rf(0, 5), rf(0, 5), rf(-1, 5)]))
    p(ESET + 0x110, CENP, 0.2)
    for i in range(3): f(CENP + 4 * i, rf(-2, 2))
    for c in range(4):
        for i in range(4): f(ESET + 0x270 + 16 * c + 4 * i, rf(-1, 1) + (1.0 if c == i else 0.0) if c < 3 else rf(-5, 5))
    for i in range(3): f(ESET + 0x300 + 4 * i, rf(0, 3))
    p(ESET + 0x380, STATEF - 0xb, 0.5); d[STATEF] = rng.choice([0, 4, 3])
    # info, camera block, group set
    p(EI + 0x40, CB, 0.02)
    w(CB + 0xbc, rng.choice([0, 1, 2, 3, 4, 5, 6, 16, 17, 25, 26, 0xffffffff]))
    w(CB + 0xa8, rng.choice([-1, -1, 0, 1, 7]))
    w(CB + 0xb8, rng.choice([0, 1, 5]))
    p(CB + 0xa0, E, 0.4); p(CB + 0xe0, GS)
    p(GS, M_F - 0xd58); p(GS + 8, V, 0.03)
    d[GSYSF] = rng.choice([0] * 15 + [4])
    f(DEFF, rf(0, 5))
    # M, its records and plane sets
    w(M_F, rng.choice([0, 1, 2])); p(M_F + 8, REC_F - 0x388)
    for k in range(2):
        rb = REC_F + 0x15d0 * k
        w(rb, rng.choice([0, 1, 2])); p(rb + 8, SUB_F - 0x490)
    for k in range(2):
        sb = SUB_F + 0x628 * k
        w(sb, rng.choice([0, 1, 2, 3, 24, 30, -1]))
        for j in range(24):
            n = [rng.uniform(-1, 1) for _ in range(3)]
            for i in range(3): f(sb + 4 + 16 * j + 4 * i, n[i])
            f(sb + 4 + 16 * j + 12, rf(-8, 3))
    # E
    for c in range(4):
        for i in range(4): f(E + 0x108 + 16 * c + 4 * i, rf(-1, 1) + (1.0 if c == i else 0.0) if c < 3 else rf(-5, 5))
    f(E + 0x1c8, rf(-20, 5)); f(E + 0x1cc, rf(-5, 30))
    for j in range(4):
        for i in range(3): f(E + 8 + 16 * j + 4 * i, rng.uniform(-1, 1))
        f(E + 8 + 16 * j + 12, rf(-8, 3))
    # V's rows and the occluder O = V+0x608
    for r_ in range(3):
        for i in range(4): f(V + 0x930 + 16 * r_ + 4 * i, rf(-1, 1) + (1.0 if r_ == i else 0.0) if i < 3 else rf(-3, 3) - (8 if r_ == 2 else 0))
    nx, ny = rng.choice([1, 4, 8]), rng.choice([1, 4, 8])
    w(O, rng.getrandbits(32))
    w(O + 0x5c0, nx + rng.choice([0, 2])); f(O + 0x5c8, rf(0, 3))
    struct.pack_into('<HH', d, O + 0x5d0, nx - 1, ny - 1)
    for i in range(2): f(O + 0x5d4 + 4 * i, rf(0, 4)); f(O + 0x5dc + 4 * i, rf(0, 8))
    p(O + 0x668, DCELLS); f(O + 0x6a0, rng.choice([-math.inf, rf(-20, 20), rf(-20, 20), math.nan]))
    w(O + 0x6b0, rng.choice([1, 8, 64])); p(O + 0x6b8, PCELLS)
    w(O + 0x6c0, rng.choice([1, 2, 4])); p(O + 0x6c8, LEVELS)
    d[O + 0x6da] = rng.choice([0xff, 0, 1, 2]); d[O + 0x6de] = rng.choice([0, 0, 0, 1, 2, 3])
    for j in range(80): f(DCELLS + 8 * j, rf(-30, 0))
    for j in range(64): f(PCELLS + 12 * j, rf(-30, 0)); f(PCELLS + 12 * j + 4, rf(-30, 0))
    for j in range(4): struct.pack_into('<HxxH', d, LEVELS + 6 * j, rng.choice([1, 2, 4]), rng.randrange(32))
    present = rng.choice([3] * 30 + [0, 1, 2])
    return bytes(d), present, (nx, ny)

def run(c, rng):
    d, present, grid = c
    uc.mem_write(DATA, d); uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[], rng=rng, grid=grid)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, 0x7777), (UC_ARM64_REG_X1, DATA + ESET if present & 1 else 0),
                  (UC_ARM64_REG_X2, DATA + EI if present & 2 else 0), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return st['ev'], uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        c = make(rng)
        ev, res = run(c, rng)
        out.write(c[0] + struct.pack('<I', c[1]) + struct.pack('<I', len(ev)))
        for e in ev: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(struct.pack('<I', res))
print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
print('unreached: ' + (' '.join('%x' % a for a in sorted(COV - hits)) or 'none'), file=sys.stderr)
