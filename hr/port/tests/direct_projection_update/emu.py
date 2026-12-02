# Runs the engine's direct projection update f_80353bc0 under unicorn and writes each case with the engine's results for
# host_libs.cpp, which runs sead::DirectProjection::UpdateAttributesForDirectProjection (libs/src/sead/sead_Projection.cpp)
# on the same bytes. pacibsp / autibsp patched to nop, retab to ret. math_atan2f 0x85755bc0 is hooked: s0 = atan2 of
# s0, s1 in double rounded to float (the SDK's within its error), then ret. [g_84ca5858] points at the case's global
# depth mode word.
# Cases: P's 0xf8 bytes with the flag +0xf0 (1 mostly), +0xa, +0xb (-1..3), a matrix (orthographic, perspective with
# [3][2] = -1, random, singular, specials) and the global mode (0..3). Every run zeroes the registers and the stack,
# flushes the translation-block cache and must stop at the return address (assert).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/direct_projection_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 global mode, 0xf8 bytes P; then 0xf8 bytes P after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FN, ATAN, GDM = 0x80353bc0, 0x85755bc0, 0x84ca5858
COVER = [(0x80353bc0, 291)]
DATA, P, MODE = 0x10000000, 0x10000000, 0x10000100
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
struct.pack_into('<I', img0, ATAN - B, 0xd65f03c0)
struct.pack_into('<Q', img0, GDM - B, MODE)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, 0x1000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def bf(b): return struct.unpack('<f', struct.pack('<I', b & 0xffffffff))[0]
def atan_hook(uc, addr, size, ud):
    # (atan2 in double rounded to float: within an ulp of the SDK's math_atan2f)
    y = bf(uc.reg_read(UC_ARM64_REG_S0)); x = bf(uc.reg_read(UC_ARM64_REG_S1))
    r = math.atan2(y, x)
    uc.reg_write(UC_ARM64_REG_S0, fb(r) if r == r else 0x7fc00000)
uc.hook_add(UC_HOOK_CODE, atan_hook, begin=ATAN, end=ATAN)

COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0x7f800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x7f7fffff, fb(rng.uniform(-3e38, 3e38)), rng.getrandbits(32)])

def matrix(rng):
    k = rng.random()
    if k < 0.3:   # orthographic
        l, r = rng.uniform(-50, 0), rng.uniform(0.1, 50); b, t = rng.uniform(-50, 0), rng.uniform(0.1, 50)
        n, f = rng.uniform(-100, 10), rng.uniform(10, 500)
        m = [2 / (r - l), 0, 0, -(r + l) / (r - l), 0, 2 / (t - b), 0, -(t + b) / (t - b),
             0, 0, -2 / (f - n), -(f + n) / (f - n), 0, 0, 0, 1]
        if rng.random() < 0.5: m[10], m[11] = -1 / (f - n), -n / (f - n)
    elif k < 0.6:   # perspective
        n, f = rng.uniform(0.05, 5), rng.uniform(10, 5000); fy = rng.uniform(0.2, 2.5); a = rng.uniform(0.5, 3)
        c = 1 / math.tan(fy / 2)
        ox, oy = (rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3)) if rng.random() < 0.5 else (0, 0)
        m = [c / a, 0, ox, 0, 0, c, oy, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0]
        if rng.random() < 0.3: m[10], m[11] = -f / (f - n), -f * n / (f - n)
    elif k < 0.75:
        m = [rng.uniform(-3, 3) for _ in range(16)]
    elif k < 0.85:   # singular
        m = [rng.uniform(-3, 3) for _ in range(16)]
        r = rng.randrange(4); s = rng.randrange(4)
        for c in range(4): m[4 * r + c] = m[4 * s + c] * 2 if s != r else 0
    else:
        m = [rng.uniform(-3, 3) for _ in range(16)]
    w = [fb(x) for x in m]
    sp = 0.3 if k >= 0.85 else 0.02
    return [fspecial(rng) if rng.random() < sp else x for x in w]

def make(rng):
    p = bytearray(rng.getrandbits(8) for _ in range(0xf8))
    p[0xf0] = 1 if rng.random() < 0.9 else rng.choice([0, 2, 0xff])
    p[0x0a] = rng.choice([0, 0, 1, 2])
    p[0x0b] = rng.choice([0, 1, 2, 3, 0xff, 2, 0]) 
    struct.pack_into('<16I', p, 0x98, *matrix(rng))
    return rng.choice([0, 1, 2, 3, 0, 1]), bytes(p)

def run(mode, p):
    uc.mem_write(DATA, bytes(0x1000))
    uc.mem_write(P, p)
    uc.mem_write(MODE, struct.pack('<I', mode))
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, P), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, 0), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return bytes(uc.mem_read(P, 0xf8))

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for i in range(n):
            mode, p = make(rng)
            out.write(struct.pack('<I', mode) + p + run(mode, p))
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
