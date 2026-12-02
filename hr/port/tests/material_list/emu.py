# Runs the engine's slot -> entry table loop of shape_material_list_driver (0x80444424..0x80444490) under unicorn and
# writes the cases with the engine's results for host.cpp / host_libs.cpp. Entered at 0x80444424 with [sp + 0xa8] the
# table (ShapeResource + 0x5d0; the 23 slots of 0x40 bytes sit before it), stopped at 0x80444490.
# Inputs: 23 slots, each with a program or not (+0x18) and an owner slot (+0x3d): itself, an earlier or later slot
# (later: the table's old byte is taken), or a random one below 23; the table's old bytes random.
# File: u32 n; per case: the 23 slots (0x40 bytes each), the table before (23 bytes), the table after (23 bytes).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/material_list/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ():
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

RES = D
SLOTS, TABLE = RES, RES + 0x5d0


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        density = rng.random()
        slots = bytearray(rng.getrandbits(8) for _ in range(23 * 0x40))
        for u in range(23):
            has = rng.random() < density
            struct.pack_into('<Q', slots, 0x40 * u + 0x18, rng.getrandbits(64) | 1 if has else 0)
            k = rng.random()
            owner = u if k < 0.6 else rng.randrange(0, u + 1) if k < 0.8 else rng.randrange(23)
            slots[0x40 * u + 0x3d] = owner
        before = bytes(rng.getrandbits(8) for _ in range(23))
        uc.mem_write(SLOTS, bytes(slots))
        uc.mem_write(TABLE, before + bytes(9))
        run(0x80444424, (), stop=0x80444490, sp_words=[(0xa8, TABLE)])
        out.write(bytes(slots) + before + bytes(uc.mem_read(TABLE, 23)))


main()
