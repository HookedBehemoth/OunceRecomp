# Writes the cases for host_libs.cpp. File: u32 n; per case: s32 index, u64 the wind's offset in the source.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_wind/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, F, OBJ, STUB = 0x80000000, 0x83444850, 0x10000000, 0x30000000
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, img), uc.mem_map(STUB, 0x1000)
n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
for i in range(n):
    index = rng.choice((rng.randrange(-3, 10), rng.getrandbits(31), -rng.getrandbits(31)))
    uc.reg_write(UC_ARM64_REG_X0, OBJ), uc.reg_write(UC_ARM64_REG_X1, index & 0xffffffff), uc.reg_write(UC_ARM64_REG_X30, STUB)
    uc.emu_start(F, STUB, count=100)
    assert uc.reg_read(UC_ARM64_REG_PC) == STUB
    out.write(struct.pack('<iQ', index, uc.reg_read(UC_ARM64_REG_X0) - OBJ))
