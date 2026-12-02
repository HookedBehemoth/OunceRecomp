# Runs the engine's draw_run_list_bound 0x835b4c50 (the most runs two run lists' intersection can give) under unicorn and
# writes the cases with the engine's results for host.cpp / host_libs.cpp.
# Inputs: LOD counts and submesh counts around 0 and 1, small, and any s32 (INT_MIN, INT_MAX, -1 included).
# File: u32 n; per case: s32 LOD count, s32 submesh count, s32 the result.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/run_list_bound/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x835b4c50, 0x835b4c6c),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)


def run(entry, args, stop=END, sp_words=None):
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    if sp_words:
        for off, v in sp_words:
            uc.mem_write(STK + 0x8000 + off, struct.pack('<Q', v))
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4,
                     UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7), args):
        uc.reg_write(r, v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(entry, stop, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)


def value(rng):
    k = rng.random()
    if k < 0.3:
        return rng.choice([0, 1, 2, -1, -2, 0x7fffffff, -0x80000000, 0x7ffffffe])
    if k < 0.7:
        return rng.randrange(-4, 300)
    return rng.getrandbits(32) - (1 << 31)


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        lods, subs = value(rng), value(rng)
        r = run(0x835b4c50, (lods & 0xffffffff | rng.getrandbits(32) << 32, subs & 0xffffffff | rng.getrandbits(32) << 32))
        out.write(struct.pack('<iiI', lods, subs, r & 0xffffffff))


main()
