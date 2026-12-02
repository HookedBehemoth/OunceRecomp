# Runs actor_records_read_a 0x82c1d750 under unicorn (one to three frames on the same lists) and writes the cases for
# host_libs.cpp. The blocks' virtual +0x28 (the alignment) is a stub, +0x40 the engine's own default (not called); acosf
# is Python's. Random counters, records (some NaN, zero or infinite velocities), kinds, pools and key tables.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/gather_list_read/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 frames, per frame the region before, the region after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x40000, 0x20000000, 0x30000000
END = STUB + 0x800
LIST, SYS, MAN, RING, LAYOUT, MEMBERS, RNG, KEYS, UK, SK, VT, GPU, ITEMS, APTR, AREC, PPTR, PREC = (D, D + 0x400, D + 0x1000, D + 0x2000, D + 0x2200,
    D + 0x2240, D + 0x2400, D + 0x2800, D + 0x3000, D + 0x3100, D + 0x3400, D + 0x4000, D + 0x1c000, D + 0x24000, D + 0x24400, D + 0x2c000, D + 0x2d000)
FN, FN_END = 0x82c1d750, 0x82c1e6f0
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, rd64(0x84c9f2c8) - B, SYS)
struct.pack_into('<Q', img, rd64(0x84c9df08) - B, RNG)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
def acosf(uc, a, s, u):
    v = struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_ARM64_REG_S0)))[0]
    r = math.acos(v) if -1 <= v <= 1 else math.nan
    uc.reg_write(UC_ARM64_REG_S0, 0x7fc00000 if r != r else struct.unpack('<I', struct.pack('<f', r))[0])
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, acosf, begin=0x83c61d90, end=0x83c61d90)
hits = set()
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=FN_END - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        put('B', LIST, rng.choice((0, 1, 1)))
        put('IIII', LIST + 0x10, 0, rng.choice((1, 2, 2)), rng.randrange(2), 0), put('I', LIST + 0x20, 2), put('Q', LIST + 0x28, RING)
        put('II', LIST + 0x34, rng.randrange(2), rng.randrange(2)), put('I', LIST + 0xb8, rng.randrange(3))
        put('Q', SYS + 0x120, MAN), put('Q', SYS + 0x2b0, rng.choice((0, 2, 4, 2, 1)))
        put('IIQIIQ', MAN + 0xbe0, 5, 0, UK, 6, 0, SK)
        for j in range(0x140): m[UK - D + j] = rng.getrandbits(8)
        for j in range(6): put('IIff', SK + 16 * j, rng.getrandbits(32), rng.randrange(2), rng.uniform(0, 3), rng.uniform(0, 3))
        put('QQQ', VT + 0x28, STUB, 0, 0), put('Q', VT + 0x40, rd64(0x84cb4fb0))
        offs = {0: 0, 1: 4, 2: 8, 3: 12, 4: 16, 5: 20, 6: 24, 7: 28, 8: 32, 9: 36, 10: 40, 11: 44, 12: 0x40, 13: 0x2000, 14: 0x8000}
        for k, o in offs.items(): put('III', MEMBERS + 12 * k, 0, o, 0)
        put('Q', LAYOUT, MEMBERS)
        for j in range(2): put('Q', RING + 0x90 * j, VT), put('QQ', RING + 0x90 * j + 0x10, LAYOUT, GPU + 0xc000 * j)
        for j in range(4): put('I', RNG + 4 * j, rng.getrandbits(32))
        cap = rng.choice((7, 31, 64, 3))
        put('QII', LIST + 0xa8, KEYS, 0, cap)
        for j in range(2):
            put('IIQ', LIST + 0xc8 + 16 * j, rng.choice((4, 16, 200)), 0, ITEMS + 0x4000 * j)
            c = rng.choice((3, 12, 50, 0))
            put('iiQQ', LIST + 0x68 + 32 * j, 0, c, APTR + 0x200 * j, AREC + 0x2000 * j)
            for k in range(60): put('Q', AREC + 0x2000 * j + 0x4c * k, AREC + 0x2000 * j + 0x4c * (k + 1) if k < 59 else 0)
            c = rng.choice((2, 20, 60))
            put('iiQQ', LIST + 0xe8 + 32 * j, 0, c, PPTR + 0x400 * j, PREC + 0x4000 * j)
            for k in range(70): put('Q', PREC + 0x4000 * j + 0x28 * k, PREC + 0x4000 * j + 0x28 * (k + 1) if k < 69 else 0)
        frames = rng.randrange(1, 4)
        ids = [(rng.getrandbits(24), rng.getrandbits(8), rng.choice((5, 6, 0x40000006, 0x20000005, 0x80000007, 0))) for _ in range(12)] + [(0, 0, 5)]
        out.write(struct.pack('<I', frames))
        for fr in range(frames):
            if fr: m = bytearray(uc.mem_read(D, RSIZE))
            for j in range(2):
                g = GPU + 0xc000 * j
                for k in range(12): put('I', g + 4 * k, rng.choice((0, 1, 5, 20, 40)))
                if rng.random() < 0.2: put('I', g + 4, rng.choice((127, 128, 129, 180)))
                for k in range(130):
                    a = g + 0x40 + 0x30 * k
                    idn = rng.choice(ids)
                    v = [rng.choice((0.0, rng.uniform(-2, 2))) for _ in range(3)]
                    if rng.random() < 0.06: v[rng.randrange(3)] = rng.choice((math.nan, math.inf, 1e-15, 1e25))
                    put('IIIIfffIfffI', a, idn[0], idn[1], rng.getrandbits(32), idn[2], *[rng.uniform(-50, 50) if rng.random() < 0.93 else math.nan for _ in range(3)], rng.getrandbits(32), *v, rng.getrandbits(32))
                for k in range(180):
                    a = g + 0x2000 + 0x40 * k
                    put('iIIIfffIffffffff', a, rng.choice((0, 1, 2, 3, -1)), rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32), *[rng.uniform(-5, 5) for _ in range(3)],
                        rng.randrange(8), *[rng.uniform(-5, 5) for _ in range(8)])
                for k in range(0x30 * 42): m[g - D + 0x8000 + k] = rng.getrandbits(8)
            uc.mem_write(D, bytes(m))
            uc.reg_write(UC_ARM64_REG_X0, LIST)
            uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
            uc.ctl_flush_tb()
            try: uc.emu_start(FN, END)
            except UcError as e: print('case', i, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), file=sys.stderr); raise
            assert uc.reg_read(UC_ARM64_REG_PC) == END
            out.write(bytes(m) + bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / 998' % len(hits), file=sys.stderr)
main()
