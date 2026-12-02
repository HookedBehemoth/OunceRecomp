# Runs parts of the terrain tile load under unicorn and writes the cases for host_libs.cpp: 0 the descriptor's copy f_83a70b20 (the
# resource type's virtual +0x28 is a logged stub), 1 the node search by serial f_83a73f60, 2 the texels' decoder f_80eb8460.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_tile_parts/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 argument, u32 region size, the region before, u64 x0, the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x40000, 0x20000000, 0x30000000
END = STUB + 0x800
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
FNR = ((0x83a70b20, 0x83a70db8), (0x83a73f60, 0x83a74008), (0x83a79de0, 0x83a79e98), (0x80eb8460, 0x80eb8e58))
for lo, hi in FNR + ((0x83a74010, 0x83a74030),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def clone(uc, a, s, u):                    # the calls' arguments go into the region; the result is the argument + 8
    uc.mem_write(D + 0x3f00, struct.pack('<QQI', x(0), x(1), x(2) & 0xffffffff)); uc.reg_write(UC_ARM64_REG_X0, x(1) + 8); ret()
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370), uc.hook_add(UC_HOOK_CODE, clone, begin=STUB + 0x10, end=STUB + 0x10)
hits = set()
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)
FN = (0x83a70b20, 0x83a73f60, 0x80eb8460)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        kind, arg, size = rng.choice((0, 1, 1, 2, 2)), 0, 0x4000
        if kind == 2: size = RSIZE
        m = bytearray(size)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        if kind == 0:
            for a in (D, D + 0x400):
                m[a - D:a - D + 0x1d0] = rng.randbytes(0x1d0)
                for o, cap, w in ((0x40, 16, 1), (0x60, 16, 1), (0x80, 8, 1), (0x1a0, 16, 2)):
                    text = bytes(rng.choice(b'abcxyz') for _ in range(rng.randrange(0, cap)))
                    top = a + o + 0xc if rng.random() < 0.8 else a + 0x800 + o
                    put('Qi', a + o, top, cap if top == a + o + 0xc else rng.choice((4, 8, 24)))
                    for q, ch in enumerate(text + b'\0'): put('H' if w == 2 else 'B', top + q * w, ch)
                put('Q', a + 0x38, rng.choice((0, D + 0x1800)))
            put('Q', D + 0x1800, D + 0x1810), put('Q', D + 0x1810 + 0x28, STUB + 0x10)
            args = (D, D + 0x400)
        elif kind == 1:
            count = rng.choice((0, 1, 2, 3, 8, 17, 30, 31))
            serials = sorted(rng.sample(range(0, 60), count))
            for q, s in enumerate(serials): put('I', D + 0x1000 + 0x60 * q + 4, s | rng.getrandbits(2) << 30), put('Q', D + 0x800 + 8 * q, D + 0x1000 + 0x60 * q)
            order = list(range(count)); rng.shuffle(order)
            for q, o in enumerate(order): put('Q', D + 0xa00 + 8 * q, D + 0x1000 + 0x60 * o)
            put('iiQ', D + 0x50, count, 0, D + 0xa00), put('iiQ', D + 0x60, rng.choice((0, count)), 32, D + 0x800)
            arg = rng.choice(serials) if serials and rng.random() < 0.85 else rng.randrange(60)
            args = (D, arg)
        else:
            n2 = rng.choice((0, 1, 2, 3, 4, 5, 8, 9, 16, 17)); border = rng.randrange(3)
            put('HBB', D + 2, n2, border, rng.choice((1, 3, 5, 7, 9, 0xa, 0xc, 0xe, 0x14, 0x15, 0x1a, 0x1e, 0x27, 0x28, 0x2f)) if rng.random() < 0.5 else rng.randrange(0x60))
            put('HH', D + 6, rng.getrandbits(16) & ~0x7000 | rng.randrange(3) << 12, rng.getrandbits(16))
            m[0x20000:0x20000 + 0xd000] = rng.randbytes(0xd000)
            args = (D + 0x1000, D + 0x20000, 0, 0, D)
        uc.mem_write(D, bytes(m))
        for q, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + q, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(FN[kind], END)
        except UcError as e: print('case', i, 'kind', kind, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<III', kind, arg, size) + bytes(m) + struct.pack('<Q', (0, x(0), x(0) & 1)[kind]) + bytes(uc.mem_read(D, size)))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
main()
