# Runs the engine's tera_normalmap_draw block value code under unicorn: the output width clamp 0x809f1ed8..0x809f1ee4
# and the block values 0x809f2138..0x809f2190 (the stack slots of blocks 0 / 1 / 4 / 5 and block 3's zeros at
# x29 - 0x48), on random / edge s, output and input widths, and writes the cases for host.cpp.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_normalmap/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 s bits, u16 output w, u16 input w, u32 blocks[6][4] (the engine's).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
D, STK = 0x10000000, 0x20000000
uc.mem_map(D, 0x1000)
uc.mem_map(STK, 0x10000)
SP, FP = STK + 0x8000, STK + 0x8000 + 0xa0
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

def floats(rng):
    return rng.choice([0x3f800000, 0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0x7fa00001, 0xffc12345,
                       0x00000001, 0x00400000, 0x7f7fffff, 0x41000000, rng.getrandbits(32),
                       struct.unpack('<I', struct.pack('<f', rng.uniform(-10, 10)))[0]])

def width(rng):
    return rng.choice([0, 1, 2, 3, 4, 65, 129, 257, 260, 512, 1024, 2080, 0xffff, rng.getrandbits(16)])

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for _ in range(n):
        s, ow, iw = floats(rng), width(rng), width(rng)
        uc.mem_write(D, struct.pack('<H', ow) + bytes(0x3e) + struct.pack('<H', ow))   # output +0x40
        uc.mem_write(D + 0x100, bytes(0x40) + struct.pack('<H', iw))                   # input +0x40
        uc.mem_write(STK, b'\xa5' * 0x10000)
        uc.reg_write(UC_ARM64_REG_X1, D)
        uc.ctl_flush_tb()
        uc.emu_start(0x809f1ed8, 0x809f1ee4)
        assert uc.reg_read(UC_ARM64_REG_PC) == 0x809f1ee4, hex(uc.reg_read(UC_ARM64_REG_PC))
        uc.reg_write(UC_ARM64_REG_X23, D + 0x100)
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X29, FP)
        uc.reg_write(UC_ARM64_REG_X22, D + 0x200)
        uc.reg_write(UC_ARM64_REG_V8, s)
        uc.ctl_flush_tb()
        uc.emu_start(0x809f2138, 0x809f2190)
        assert uc.reg_read(UC_ARM64_REG_PC) == 0x809f2190, hex(uc.reg_read(UC_ARM64_REG_PC))
        rd = lambda a: bytes(uc.mem_read(a, 16))
        blocks = [rd(SP + 0x28), rd(SP + 0x18), bytes(16), rd(FP - 0x48), rd(SP + 0x48), rd(SP + 0x38)]
        out.write(struct.pack('<IHH', s, ow, iw) + b''.join(blocks))

main()
