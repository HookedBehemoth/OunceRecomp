# Runs the engine's vfx_compute_pass 0x80664620 (whole, with vfx_compute_2x1 0x81260fc0 and their leaves and the bind
# helpers as the image's code; PAC patched over the image) under unicorn and writes each case with the engine's events
# for host.cpp, which runs hr/port/vfx/compute.cpp (with the bind ports) on the same bytes (mapped at the same
# addresses) and compares. Hooked: f_81269c40 (the program bind, patched to ret: logged with the info block, a random
# bool), f_812bd7f0 (the dispatch, patched to ret), the callback objects' / modules' / renderers' vfuncs (stub
# vtables), the NVN BindUniformBuffer / BindStorageBuffer procs (stub). uc.ctl_flush_tb() before every run; the stop
# pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_compute/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region DATA..+SIZE, u64 args (program, copy, mask, core); u32 events (u32 len, u64
# values); the region after.
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END, FN2, FN2_END = 0x80000000, 0x80664620, 0x80664828, 0x81260fc0, 0x8126131c
PBIND, DISPATCH = 0x81269c40, 0x812bd7f0
DATA, SIZE, STUB, STK, END = 0x10000000, 0x6000, 0x20000000, 0x400000, 0x500000
SYS, LISTS, CBOBJ, VT_CB, CORE900, CORE918, CORE748, GROUPS, ARRS, COUNTS = (0x0, 0x1000, 0x1100, 0x1200, 0x1800,
                                                                         0x1840, 0x1880, 0x1a00, 0x1b00, 0x1c00)
EMS, OWN, MODS, RENS, MOBJ, VT_M, ROBJ, VT_R, IDX, CMD, VC = (0x2000, 0x4000, 0x4400, 0x4480, 0x4500, 0x4600, 0x4700,
                                                            0x4800, 0x4c00, 0x5000, 0x5100)
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img = bytearray(img.tobytes())
for a in (PBIND, DISPATCH): struct.pack_into('<I', img, a - B, 0xd65f03c0)
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x1000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
# stub ids: 0 cb +0x1c0, 1 cb +0x150, 2 cb +0x1c8, 3 cb +0x160, 4 cb +0x168, 5 module +0x380, 6 renderer +0x3a0,
# 7 renderer +0x4f8, 10 BindUniformBuffer, 11 BindStorageBuffer
def stub(k): return STUB + 16 * k
uc.mem_write(img64(0x84cadb38), struct.pack('<Q', stub(10)))
uc.mem_write(img64(0x84cadb40), struct.pack('<Q', stub(11)))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
R = lambda x: uc.reg_read(x)
X = [UC_ARM64_REG_X0 + i for i in range(5)]
def rel(v): return (v - DATA) & 0xffffffffffffffff if DATA <= v < DATA + 0x10000 else v
def on_stub(uc, addr, size, ud):
    k = (addr - STUB) // 16
    x = [R(r_) for r_ in X]
    if k in (10, 11):
        st['ev'].append((k, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3], x[4]))
        return
    if k <= 4:
        ev = (k, rel(x[0]), x[1], rel(x[2]))
        if k == 1:
            v = st['rng'].choice([0, 1, 1, 1, 0x100, 3]); uc.reg_write(UC_ARM64_REG_X0, v); ev += (v,)
    else:
        ev = (k, rel(x[0]), x[1])
    st['ev'].append(ev + tuple(struct.unpack('<17Q', uc.mem_read(x[3] if k <= 4 else x[2], 0x88))))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x100)
def on_pbind(uc, addr, size, ud):
    x = [R(r_) for r_ in X]
    v = st['rng'].choice([1, 1, 1, 0, 0x100])
    uc.reg_write(UC_ARM64_REG_X0, v)
    st['ev'].append((8, rel(x[0]), x[1], rel(x[2])) + tuple(struct.unpack('<17Q', uc.mem_read(x[3], 0x88))) + (v,))
uc.hook_add(UC_HOOK_CODE, on_pbind, begin=PBIND, end=PBIND)
def on_dispatch(uc, addr, size, ud):
    x = [R(r_) for r_ in X]
    st['ev'].append((9, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3] & 0xffffffff))
uc.hook_add(UC_HOOK_CODE, on_dispatch, begin=DISPATCH, end=DISPATCH)
COV = set(range(FN, FN_END, 4)) | set(range(FN2, FN2_END, 4)); hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1); uc.hook_add(UC_HOOK_BLOCK, block, begin=FN2, end=FN2_END - 1)

SPECIAL = [0.0, -0.0, math.inf, -math.inf, math.nan, 1e-30]
def make(rng):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    def q(off, v): struct.pack_into('<Q', d, off, v & 0xffffffffffffffff)
    def w(off, v): struct.pack_into('<I', d, off, v & 0xffffffff)
    def f(off, v): struct.pack_into('<f', d, off, v)
    def P(off, v): q(off, DATA + v)
    # callback objects (8) with one vtable
    for i in range(8): P(CBOBJ + 0x10 * i, VT_CB)
    for slot, k in ((0x1c0, 0), (0x150, 1), (0x1c8, 2), (0x160, 3), (0x168, 4)): q(VT_CB + slot, stub(k))
    for j, off in enumerate((0xd18, 0xd30, 0xd48, 0xd60, 0xe68, 0xe80)):
        P(SYS + off, LISTS + 0x10 * j)
        w(SYS + off + 8, rng.choice([0, 0, 1, 2]))
        for i in range(2): P(LISTS + 0x10 * j + 8 * i, CBOBJ + 0x10 * rng.randrange(8))
    # core tables
    P(SYS + 0x900, CORE900); P(SYS + 0x918, CORE918); P(SYS + 0x748, CORE748)
    for i in range(4): P(CORE748 + 0x18 * i, 0x5800)
    w(SYS + 0x708, rng.randrange(-4, 8))
    # groups
    ng = rng.choice([0, 1, 2, 3])
    P(SYS + 0x4c0, GROUPS); w(SYS + 0x4c8, ng); P(SYS + 0x4d8, COUNTS)
    for k in range(3):
        P(GROUPS + 0x18 * k, ARRS + 0x20 * k); w(COUNTS + 4 * k, rng.choice([0, 1, 2, 3, -1]))
        for j in range(4): P(ARRS + 0x20 * k + 8 * j, EMS + 0x1000 * rng.randrange(2))
    # emitters
    for e in (EMS, EMS + 0x1000):
        w(e + 0x20, rng.choice([2, 2, 2, 1])); d[e + 0x24] = rng.choice([1, 1, 1, 0]); d[e + 0x25] = rng.choice([0, 0, 0, 1, 2])
        q(e + 0x98, rng.getrandbits(64) if rng.random() < 0.9 else 0)
        f(e + 0xdc, rng.choice(SPECIAL) if rng.random() < 0.2 else rng.uniform(-1, 3))
        P(e + 0x88, OWN); P(e + 0x38, MODS); P(e + 0x50, RENS)
        P(e + 0x668, IDX); w(e + 0x670, rng.choice([0, 1, 3])); P(e + 0x710, IDX + 0x20); w(e + 0x718, rng.choice([0, 1, 2]))
        w(e + 0x7c, rng.choice([0, 1, 64, 1000, rng.getrandbits(32)]))
    for i in range(0x40): d[IDX + i] = rng.randrange(8)
    for i in range(8):
        P(MODS + 8 * i, MOBJ + 0x10 * i); P(MOBJ + 0x10 * i, VT_M)
        P(RENS + 8 * i, ROBJ + 0x10 * i); P(ROBJ + 0x10 * i, VT_R)
    q(VT_M + 0x380, stub(5)); q(VT_R + 0x3a0, stub(6)); q(VT_R + 0x4f8, stub(7))
    for off in (0x50, 0x58, 0x60, 0x68):
        d[OWN + off] = rng.choice([0, 1, 7, 0xff, 0x80]); w(OWN + off + 4, rng.choice([3, 4, 3, 4, 0]))
    w(OWN + 0x70, rng.choice([0, 1, 32, 64, -1, rng.getrandbits(32)]))
    P(VC, 0x5900); P(VC + 8, 0x5a00)
    args = (rng.randrange(-2, 8), rng.choice([0, 1, 2, -1, 0x80000000, rng.getrandbits(32)]),
            rng.getrandbits(64), rng.randrange(4))
    return bytes(d), args

def run(c, rng):
    d, (program, copy, mask, core) = c
    uc.mem_write(DATA, d); uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[], rng=rng)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, DATA + SYS), (UC_ARM64_REG_X1, DATA + CMD), (UC_ARM64_REG_X2, program & 0xffffffff),
                  (UC_ARM64_REG_X3, copy & 0xffffffff), (UC_ARM64_REG_X4, mask), (UC_ARM64_REG_X5, DATA + VC),
                  (UC_ARM64_REG_X6, core), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=500000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return st['ev'], bytes(uc.mem_read(DATA, SIZE))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        c = make(rng)
        ev, after = run(c, rng)
        out.write(c[0] + struct.pack('<qqQq', c[1][0], c[1][1] - (1 << 32) if c[1][1] >= 1 << 31 else c[1][1], c[1][2], c[1][3]))
        out.write(struct.pack('<I', len(ev)))
        for e in ev: out.write(struct.pack('<I%dQ' % len(e), len(e), *e))
        out.write(after)
print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
print('unreached: ' + (' '.join('%x' % a for a in sorted(COV - hits)) or 'none'), file=sys.stderr)
