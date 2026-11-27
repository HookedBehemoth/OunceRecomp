# Runs the engine's f_857528c0 (musl __rem_pio2_large, with scalbn 0x8575b9a0 and math_floor 0x85754c00 from the
# image) under unicorn on random and edge inputs and writes the cases with the engine's y[] and return value for
# host.cpp. Inputs as the three callers make them: x[] 24-bit chunks (as doubles; x[0] in [2^23, 2^24) mostly, zero
# and short chunks too), nx 1..3 (1..8 at times: the 8-wide loops), e0 from 0 to 16360 (the long double range; the low and high ends
# and the table's last entries included; q0 = 0 (the recompute: z is whole) and q0 = 1, 2, -1, -2 often), prec 0..3. pacibsp / retab / autibsp patched. A coverage list of the
# instructions not reached goes to stderr.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/rem_pio2_large/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x85752800, 0x85753c00), (0x8575b900, 0x8575ba80), (0x85754c00, 0x85754c10)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, STK, RET = 0x10000000, 0x20000000, 0x20200000
uc.mem_map(DATA, 0x1000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000)
uc.mem_write(RET, struct.pack('<I', 0xd65f03c0))
XA, YA = DATA, DATA + 0x100
cov = set()
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: cov.add(a), begin=0x857528c0, end=0x85753b70)

def case(rng):
    r = rng.random()
    nx = rng.choice([1, 1, 2, 3, 3]) if r > 0.1 else rng.randint(1, 14 - 6)   # m = jx + jk < 20
    prec = rng.randrange(4)
    r = rng.random()
    if r < 0.6: e0 = rng.randint(0, 1100)
    elif r < 0.75: e0 = rng.randint(0, 120)
    elif r < 0.9: e0 = rng.randint(1100, 16360)
    elif r < 0.95: e0 = 24 * rng.randint(1, 600) + rng.choice([-2, -1, 0, 1, 2])   # q0 = 0, 1, 2 and -1, -2
    else: e0 = rng.choice([0, 1, 2, 3, 4, 23, 24, 25, 26, 27, 16300, 16340, 16359, 16360])
    x = []
    for i in range(nx):
        r = rng.random()
        if i == 0: v = rng.randint(1 << 23, (1 << 24) - 1) if r < 0.85 else rng.randint(1, (1 << 24) - 1)
        elif r < 0.15: v = 0
        elif r < 0.25: v = rng.choice([1, (1 << 24) - 1, 1 << 23])
        else: v = rng.randint(0, (1 << 24) - 1)
        x.append(float(v))
    return x, e0, nx, prec

# Inputs whose prec-3 reduction recomputes with k = 2 (jz 6 -> 8: the 8-wide loops over jz), found with the port
# instrumented (q0 = 0, random chunks: about one in 2^24); each run with prec 0..3
FIXED = [([9786612.0, 11372598.0, 11567444.0], 1392), ([10467192.0, 4042785.0], 3744), ([14508203.0, 8953517.0], 11400),
         ([10912158.0, 6243896.0], 4008), ([10012829.0, 16001803.0, 7649891.0], 984), ([16575051.0], 12552),
         ([13175289.0, 8356491.0], 13872), ([12717861.0, 13551615.0, 399903.0], 6192),
         ([13388624.0, 5464447.0, 11470416.0], 8688), ([14067304.0], 12792),
         ([13740689.0, 9807065.0, 9417208.0], 12048), ([11740685.0, 15597287.0], 8976)]
FIXED = [(x, e0, len(x), p) for x, e0 in FIXED for p in range(4)]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for i in range(n):
        x, e0, nx, prec = FIXED[i] if i < len(FIXED) else case(rng)
        uc.mem_write(DATA, bytes(0x1000))
        uc.mem_write(XA, struct.pack('<%dd' % nx, *x))
        uc.mem_write(YA, struct.pack('<4Q', *(rng.getrandbits(64) for _ in range(4))))
        for r, v in ((UC_ARM64_REG_X0, XA), (UC_ARM64_REG_X1, YA), (UC_ARM64_REG_X2, e0), (UC_ARM64_REG_X3, nx),
                     (UC_ARM64_REG_X4, prec), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_LR, RET)):
            uc.reg_write(r, v)
        y0 = bytes(uc.mem_read(YA, 32))
        uc.ctl_flush_tb()
        uc.emu_start(0x857528c0, RET, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<iii', e0, nx, prec)); out.write(struct.pack('<14d', *(x + [0.0] * (14 - nx))))
        out.write(y0); out.write(bytes(uc.mem_read(YA, 32)))
        out.write(struct.pack('<i', uc.reg_read(UC_ARM64_REG_W0) - (1 << 32) if uc.reg_read(UC_ARM64_REG_W0) >> 31 & 1 else uc.reg_read(UC_ARM64_REG_W0) & 0xffffffff))
    # scalbn 0x8575b9a0 alone: random doubles (normal, subnormal, 0, inf, NaN) and n over the whole int range
    ns = n
    out.write(struct.pack('<I', ns))
    for i in range(ns):
        r = rng.random()
        xb = rng.getrandbits(64) if r < 0.6 else rng.choice([0, 1 << 63, 0x7ff0000000000000, 0xfff0000000000000,
                                                              0x7ff8000000000000, 1, 0x000fffffffffffff, 0x0010000000000000,
                                                              0x7fefffffffffffff, 0x3ff0000000000000])
        r = rng.random()
        k = (rng.randint(-3000, 3000) if r < 0.6 else rng.randint(-(1 << 31), (1 << 31) - 1) if r < 0.8 else
             rng.choice([1023, 1024, 2046, 2047, 3069, 3070, -1022, -1023, -1991, -1992, -2960, -2961, -(1 << 31),
                         (1 << 31) - 1]))
        uc.reg_write(UC_ARM64_REG_D0, xb); uc.reg_write(UC_ARM64_REG_X0, k & 0xffffffff)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_LR, RET)
        uc.ctl_flush_tb()
        uc.emu_start(0x8575b9a0, RET, count=1000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<QiQ', xb, k, uc.reg_read(UC_ARM64_REG_D0) & 0xffffffffffffffff))
    out.close()
    miss = [hex(a) for a in range(0x857528c0, 0x85753b70, 4) if a not in cov]
    sys.stderr.write(f'{len(miss)} instructions not reached: ' + ' '.join(miss) + '\n')

main()
