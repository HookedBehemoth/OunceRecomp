# Runs the A64 single-precision fadd / fsub / fmul / fdiv / fsqrt / fmadd / fminnm / fmaxnm under unicorn (FPCR 0:
# DN = 0, FZ = 0, round to nearest) on operands drawn from the special values (±0, ±inf, quiet / signalling NaNs of
# both signs with payloads, denormals, ±FLT_MAX, ±1) and random words, and writes the cases for host.cpp, which compares hr/port/math/a64_arith.h.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/a64_arith/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case u32 op (0 fadd, 1 fsub, 2 fmul, 3 fdiv, 4 fsqrt, 5 fmadd, 6 fminnm, 7 fmaxnm), u32 n, m,
# a, result (fmadd: a is the addend; fsqrt: n only).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

CODE = 0x10000
OPS = [0x1e212800, 0x1e213800, 0x1e210800, 0x1e211800, 0x1e21c000, 0x1f010800,   # s0 = op(s0, s1[, s2])
       0x1e217800, 0x1e216800]                                                    # fminnm, fmaxnm
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(CODE, 0x1000)
for k, w in enumerate(OPS): uc.mem_write(CODE + 8 * k, struct.pack('<II', w, 0xd65f03c0))
SPECIAL = [0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001, 0xff800001, 0x7fa00000,
           0xffbfffff, 0x7fc12345, 0xffd54321, 0x7f812345, 0x00000001, 0x807fffff, 0x7f7fffff, 0xff7fffff,
           0x3f800000, 0xbf800000, 0x00800000]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 200000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    v = lambda: rng.choice(SPECIAL) if rng.random() < 0.7 else rng.getrandbits(32)
    for _ in range(n):
        op = rng.randrange(len(OPS))
        x = [v(), v(), v()]
        if op == 5 and rng.random() < 0.3:       # inf x 0 products with every addend kind
            x[0], x[1] = rng.choice([(0x7f800000, 0), (0, 0xff800000), (0x80000000, 0x7f800000), (0xff800000, 0x80000000)])
        uc.reg_write(UC_ARM64_REG_FPCR, 0)
        for r, w in zip((UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2), x): uc.reg_write(r, w)
        uc.reg_write(UC_ARM64_REG_X30, CODE + 0x800)
        uc.ctl_flush_tb()
        uc.emu_start(CODE + 8 * op, CODE + 0x800, count=4)
        assert uc.reg_read(UC_ARM64_REG_PC) == CODE + 0x800, hex(uc.reg_read(UC_ARM64_REG_PC))
        r = uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff
        out.write(struct.pack('<5I', op, x[0], x[1], x[2], r))

main()
