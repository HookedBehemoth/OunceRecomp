# Runs the engine's vfx_gsys_renderer_pass_switch 0x8003bf90 (whole, with f_8003d240 / f_8003c3e0 and the renderer's
# flag slot vfx_renderer_flag_test 0x81252430 as the image's code; PAC patched) under unicorn and writes each case with
# the engine's result for host.cpp, which runs hr/port/vfx/gsys_pass_switch.cpp on the same bytes (mapped at the same
# addresses) and compares. The renderer's vtable: +0x3b0 = f_80559f60 (the devirtualised DrawPass), +0x2e0 = 0x81252430,
# +0x18 = a stub (the parameter lookup: logged; writes a random pointer or null, replayed by the host). *g_84e41668
# points at G (a second region). uc.ctl_flush_tb() before every run; the stop pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_gsys_pass_switch/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region DATA..+SIZE, G+0x300..+0x410, G+0xf2d0..+0xf2f0; u32 events (u32 len, words);
# u32 ri+0xa8 after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END = 0x80000000, 0x8003bf90, 0x8003c3d4
DATA, SIZE, G, STUB, STK, END = 0x10000000, 0x4000, 0x11000000, 0x20000000, 0x400000, 0x500000
REND, VT, RI, ESET, EM, PTRS, VALS = 0x0000, 0x100, 0x800, 0x1000, 0x2000 - 0x538, 0x2100, 0x2200
GA, GB = (0x300, 0x110), (0xf2d0, 0x20)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((FN, FN_END), (0x8003c3e0, 0x8003c414), (0x8003d240, 0x8003d274), (0x81252430, 0x8125245c)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84e41668 - B, G)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(G, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
R = lambda x: uc.reg_read(x)
def hook(uc, addr, size, ud):
    rng = st['rng']
    x0, x1, x2, x3 = (R(r_) for r_ in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3))
    s = bytes(uc.mem_read(x2, 64)); name = s[:s.index(b'\0')]
    assert struct.unpack('<Q', uc.mem_read(x1, 8))[0] == 0
    v = rng.choice([0, DATA + VALS + 4 * rng.randrange(16)])
    uc.mem_write(x1, struct.pack('<Q', v))
    st['ev'].append((1, (x0 - DATA) & 0xffffffff, x3 & 0xffffffff, name == b'NSurface/AfterDofAutoSwitchDist', (v - DATA) & 0xffffffff if v else 0))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB)
COV = set(range(FN, FN_END, 4)); hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

SPECIAL = [0.0, -0.0, math.inf, -math.inf, math.nan, 1e-30, 3e38]
def make(rng):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    ga = bytearray(rng.getrandbits(8) for _ in range(GA[1])); gb = bytearray(rng.getrandbits(8) for _ in range(GB[1]))
    def rf(lo=-10.0, hi=10.0): return rng.choice(SPECIAL) if rng.random() < 0.04 else rng.uniform(lo, hi)
    def f(buf, off, v): struct.pack_into('<f', buf, off, v)
    def q(off, v): struct.pack_into('<Q', d, off, v)
    q(REND, DATA + VT); q(VT + 0x3b0, 0x80559f60); q(VT + 0x2e0, 0x81252430); q(VT + 0x18, STUB)
    struct.pack_into('<i', d, REND + 0x10, rng.choice([7, 7, 7, 7, 6, 0]))
    q(REND + 0x28, rng.getrandbits(64) & ~(0 if rng.random() < 0.25 else 8))
    q(RI + 0x40, DATA + ESET); q(RI + 0x48, DATA + EM)
    for c in range(4):
        for i in range(4): f(d, ESET + 0x270 + 16 * c + 4 * i, rf(-1, 1) + (1.0 if c == i else 0.0) if c < 3 else rf(-20, 20))
    for k, off in enumerate((0x538, 0x540, 0x558, 0x560)): q(EM + off, DATA + PTRS + 0x10 * k)
    for i in range(3): f(d, EM + 0x548 + 4 * i, rf()); f(d, EM + 0x568 + 4 * i, rf(-2, 2))
    for j in range(16): f(d, PTRS + 4 * j, rf())
    for j in range(16): f(d, VALS + 4 * j, rf(0, 10))
    struct.pack_into('<I', ga, 0x30c - GA[0], rng.choice([0, 1, 1, 2, 0xffffffff]))
    for i in range(3): f(ga, 0x3f0 - GA[0] + 4 * i, rf(-20, 20))
    if rng.random() < 0.1: ga[0xf0:0xfc] = ga[0xfc:0x108]   # eye == target
    else:
        for i in range(3): f(ga, 0x3fc - GA[0] + 4 * i, rf(-20, 20))
    for k in range(2):
        gb[12 * k] = rng.choice([1, 1, 1, 0]); f(gb, 12 * k + 8, rf(0, 20))
    return bytes(d), bytes(ga), bytes(gb)

def run(c, rng):
    d, ga, gb = c
    uc.mem_write(DATA, d); uc.mem_write(G + GA[0], ga); uc.mem_write(G + GB[0], gb); uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[], rng=rng)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, 0x7777), (UC_ARM64_REG_X1, DATA + REND), (UC_ARM64_REG_X2, DATA + RI),
                  (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return st['ev'], struct.unpack('<I', uc.mem_read(DATA + RI + 0xa8, 4))[0]

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        c = make(rng)
        ev, res = run(c, rng)
        out.write(c[0] + c[1] + c[2] + struct.pack('<I', len(ev)))
        for e in ev: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(struct.pack('<I', res))
print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
print('unreached: ' + (' '.join('%x' % a for a in sorted(COV - hits)) or 'none'), file=sys.stderr)
