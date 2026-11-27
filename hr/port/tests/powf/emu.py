# Runs the engine's math_powf 0x85751000 (whole, with math_round, f_8571f880, f_85750a60 / a70 / a90, f_85750ac0 as
# the image's code; pacibsp / autibsp patched to nop, retab to ret) under unicorn and writes each case's (x, y, result)
# for host.cpp, which runs hr/port/math/powf.cpp's math_powf and compares the result bitwise.
# Cases: a sweep over the input space (every pair of exponent bytes of x and y, random signs and mantissas,
# 256 · 256 cases), then n random cases. Of the random ones a quarter are special-value cases (each of x and y,
# independently half the time: NaN of either sign with a random payload (quiet or signalling), ±inf, ±0, denormals,
# ±1, ±0.5, ±2, odd and even integers), the rest by class: x near 1, y integers (odd / even, with negative x), y
# halves, |y · log2 x| near the overflow and underflow bounds, raw random bits. Every run zeroes the registers,
# flushes the translation-block cache and must stop at the return address (assert).
# Coverage: the distinct instructions executed in math_powf 0x85751000..0x85751390 and its callees (241 in all).
# Mutations: single-instruction changes planted in the engine, each mutant run in a forked child (a time limit of
# 120 s; every case with an instruction-count limit) over the first 60000 cases of the sweep and the random cases; a
# mutant is caught only by a case that stops at the return address with a result that differs bitwise from the
# unmutated engine's. A fault, a count limit or the time limit is not a catch.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/powf/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 x, u32 y, u32 result.
import os, random, signal, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
POWF = 0x85751000
RANGES = [(0x85751000, 0x85751390), (0x8571f880, 0x8571f888), (0x85750a60, 0x85750a68), (0x85750a70, 0x85750a84),
          (0x85750a90, 0x85750a98), (0x85750ac0, 0x85750acc), (0x85754d40, 0x85754d48)]
POWF_PAC = [(0x85751000, 0xd503201f), (0x857511ac, 0xd503201f), (0x857511d4, 0xd503201f), (0x85751228, 0xd503201f),
            (0x85751258, 0xd503201f), (0x85751140, 0xd65f03c0), (0x857512ec, 0xd65f03c0), (0x85751314, 0xd65f03c0),
            (0x85751378, 0xd65f03c0), (0x8575138c, 0xd65f03c0)]   # pacibsp / autibsp -> nop, retab -> ret
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a_, w_ in POWF_PAC:
    assert struct.unpack_from('<I', img0, a_ - B)[0] in (0xd503237f, 0xd50323ff, 0xd65f0fff), hex(a_)
    struct.pack_into('<I', img0, a_ - B, w_)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

COV = set()
for lo, hi in RANGES: COV.update(range(lo, hi, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
hook = [uc.hook_add(UC_HOOK_BLOCK, block)]

def run(x, y, limit=20000):
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X29, 0); uc.reg_write(UC_ARM64_REG_X30, END)
    uc.reg_write(UC_ARM64_REG_S0, x); uc.reg_write(UC_ARM64_REG_S1, y)
    uc.ctl_flush_tb()
    uc.emu_start(POWF, END, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff

def fb(v): return struct.unpack('<I', struct.pack('<f', v))[0]
def special(rng):
    s = rng.getrandbits(1) << 31
    k = rng.randrange(12)
    if k == 0: return s | 0x7fc00000 | rng.getrandbits(22)                 # quiet NaN, payload
    if k == 1: return s | 0x7f800000 | (1 + rng.getrandbits(21))           # signalling NaN, payload
    if k == 2: return s | 0x7f800000                                       # inf
    if k == 3: return s                                                    # zero
    if k == 4: return s | (1 + rng.getrandbits(23) % 0x7fffff)             # denormal
    if k == 5: return s | 0x3f800000                                       # 1
    if k == 6: return s | rng.choice([0x3f000000, 0x40000000, 0x7f7fffff, 0x00800000, 0x3f7fffff, 0x3f800001])
    if k == 7: return s | fb(float(2 * rng.randrange(1, 1 << 20) + 1))     # odd integer
    if k == 8: return s | fb(float(2 * rng.randrange(1, 1 << 23)))         # even integer
    if k == 9: return s | fb(float(rng.choice([2 ** 23 + 1, 2 ** 24 - 1, 2 ** 24, 2 ** 31])))
    if k == 10: return s | 0x7fc00000                                      # the default NaN, either sign
    return rng.getrandbits(32)

def ordinary(rng):
    k = rng.randrange(9)
    if k == 0: return fb(rng.uniform(0.5, 2.0)), fb(rng.uniform(-200, 200))
    if k == 1: return fb(-rng.uniform(1e-3, 1e3)), fb(float(rng.randrange(-60, 61)))
    if k == 2: return fb(rng.uniform(0, 3)), fb(rng.randrange(-40, 41) + 0.5)
    if k == 3:                                    # |y log2 x| near 128 (overflow) or -150 (underflow)
        x = rng.uniform(1.0001, 1e6) ** rng.choice([1, -1])
        import math
        t = rng.choice([127.9, 128.0, 128.1, -149.0, -150.0, -150.1, 126.0, -126.0, 125.99, -125.99])
        return fb(x), fb(t / math.log2(x) * rng.uniform(0.999, 1.001))
    if k == 4: return fb(1.0 + rng.uniform(-1e-6, 1e-6)), fb(rng.uniform(-1e7, 1e7))
    if k == 5: return rng.getrandbits(23), fb(rng.uniform(-2, 2))   # denormal x
    if k == 6: return rng.getrandbits(31), rng.getrandbits(32)
    if k == 7: return fb(-rng.uniform(1e-3, 1e3)), rng.getrandbits(32)
    return rng.getrandbits(32), rng.getrandbits(32)

def cases(n, rng):
    out = []
    for ex in range(256):
        for ey in range(256):
            out.append(((rng.getrandbits(1) << 31) | (ex << 23) | rng.getrandbits(23),
                        (rng.getrandbits(1) << 31) | (ey << 23) | rng.getrandbits(23)))
    for i in range(n):
        if rng.random() < 0.25:
            x = special(rng) if rng.random() < 0.5 else ordinary(rng)[0]
            y = special(rng) if rng.random() < 0.5 else ordinary(rng)[1]
            if rng.random() < 0.3: x, y = special(rng), special(rng)
        else:
            x, y = ordinary(rng)
        out.append((x, y))
    return out

MUTS = [
    (0x85751024, 1),                          # b.eq B11 -> b.ne
    (0x85751044, 1 << 12),                    # ccmp .., hs -> lo
    (0x8575106c, 1 << 16),                    # ubfx #0x13 -> #0x12 (immr)
    (0x8575107c, 1 << 16),                    # asr #0x12 -> #0x13
    (0x85751094, 1 << 15),                    # fmadd -> fmsub (r)
    (0x857510a0, 1 << 12),                    # fadd -> fsub (log2 c + k)
    (0x857510b4, 1 << 15),                    # fmadd -> fmsub
    (0x857510c4, 1 << 12),                    # fmul -> fdiv (q · y)
    (0x857510d4, 1),                          # b.hs -> b.lo
    (0x857510f8, 1 << 12),                    # fsub -> fadd (ylogx - kd)
    # not planted: add w8, w8, w19 -> sub at 0x8575110c (ki ± sign_bias shifted left by 47: ±0x10000 << 47 are both
    # 2^63 mod 2^64, and the two differ by 0x20000 << 47 = 2^64: the same bits, an equivalent mutant)
    (0x85751114, 1 << 15),                    # fmadd -> fmsub
    (0x85751124, 1 << 15),                    # fmadd -> fmsub
    (0x857511c0, 1),                          # b.le -> b.gt
    (0x85751214, 1),                          # b.hi -> b.ls
    (0x85751268, 1 << 5),                     # sign_bias #0x10000 -> #0
    (0x85750a78, 1 << 12),                    # fcsel eq -> ne
    (0x85751304, 1 << 12),                    # fcsel ls -> hi
    (0x85751368, 1 << 12),                    # fcsel ne -> eq
    (0x857512d0, 1 << 12),                    # fcsel eq -> ne
    (0x857512cc, 1 << 2),                     # ccmp nzcv #4 -> #0
    (0x85751180, 1 << 20),                    # fmul s0, s0, s2 -> s0, s0, s18 (s18 is 0)
    (0x85750ac0, 1 << 12),                    # fsub -> fadd (x - x)
    # operand order: visible only when the two operands are NaNs with different payloads / signs, or when the
    # fused product's operands differ in a way that changes the rounding (never: multiplication commutes)
    # not planted: fadd s0, s0, s1 -> s0, s1, s0 at 0x857512f8 (B35: x + y only for y = ±0 with a signalling x, or
    # x = 1 with a signalling y: one NaN operand, which wins in either order: an equivalent mutant)
    (0x8575137c, (1 << 5) | (1 << 16)),       # fadd s0, s0, s1 -> s0, s1, s0 (B40: x or y NaN)
]

def run_mutant(addr, mask, ref):
    pid = os.fork()
    if pid == 0:
        signal.alarm(120)
        uc.hook_del(hook[0])
        w = struct.unpack_from('<I', img0, addr - B)[0]
        uc.mem_write(addr, struct.pack('<I', w ^ mask))
        for (x, y), r in ref:
            try:
                if run(x, y, 4000) != r: os._exit(0)
            except (UcError, AssertionError):
                continue
        os._exit(1)
    _, st = os.waitpid(pid, 0)
    return os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 200000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    cs = cases(n, rng)
    out.write(struct.pack('<I', len(cs)))
    ref = []
    sweep = 256 * 256
    for i, (x, y) in enumerate(cs):
        r = run(x, y)
        out.write(struct.pack('<3I', x, y, r))
        if i < 60000 or i >= sweep: ref.append(((x, y), r))
    out.close()
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    caught, missed = 0, []
    for addr, mask in MUTS:
        if run_mutant(addr, mask, ref): caught += 1
        else: missed.append('%x^%x' % (addr, mask))
    print('mutations: %d / %d' % (caught, len(MUTS)) + (' (not caught: %s)' % ' '.join(missed) if missed else ''),
          file=sys.stderr)

main()
