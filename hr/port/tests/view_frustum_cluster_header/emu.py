# Runs f_800759b0 0x800759b0 (the light cluster header writer) under unicorn on random / edge cluster objects and writes
# the cases for host.cpp: the object's bytes before (0x600) and the engine's +0x18 and +0x390..+0x41f after. math_logf /
# math_powf run as the image's code (the PLT stubs, the sdk's routines); pacibsp / retab / autibsp patched to nop / ret /
# nop. FPCR 0.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_frustum_cluster_header/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 any (w1), 0x600 object bytes, u32 Z after, 0x90 header bytes after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x800759b0, 0x80075c00), (0x85750900, 0x85751800)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ = 0x10000000
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(OBJ, 0x1000)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x007fffff, 0x3f800000,
           0xbf800000, 0x4f000000, 0xcf000000, 0x4effffff]
def fb(v): return struct.unpack('<I', struct.pack('<f', v))[0]
def rf(rng, lo, hi):
    r = rng.random()
    if r < 0.08: return rng.choice(SPECIAL)
    if r < 0.12: return rng.getrandbits(32)
    return fb(rng.uniform(lo, hi))

def make(rng):
    o = bytearray(rng.getrandbits(8) for _ in range(0x600))
    flags = rng.getrandbits(32)
    if rng.random() < 0.7: flags |= 2
    if rng.random() < 0.5: flags &= ~0x10
    struct.pack_into('<I', o, 0, flags)
    struct.pack_into('<i', o, 0xc, rng.choice([84, 64, 1, 0, -1, rng.randint(-5, 200), rng.getrandbits(31), -rng.getrandbits(31)]))
    for off in (0x10, 0x14):
        struct.pack_into('<i', o, off, rng.choice([32, 18, 1, 0, -1, rng.randint(-5, 100), rng.getrandbits(32) - (1 << 31)]))
    o[0x24] = rng.choice([2, 1, 0, 4, 5, rng.getrandbits(8)])
    struct.pack_into('<I', o, 0x34, rf(rng, 0.01, 5))
    struct.pack_into('<I', o, 0x38, rf(rng, 10, 5000))
    struct.pack_into('<I', o, 0x44, rng.choice([0xffffffff, 0, rng.randint(0, 100000), rng.getrandbits(32)]))
    struct.pack_into('<I', o, 0x48, rng.choice([0, 1, rng.randint(0, 5000000), rng.getrandbits(32)]))
    struct.pack_into('<I', o, 0x1b8, rf(rng, -3, 3))
    struct.pack_into('<I', o, 0x1cc, rf(rng, -3, 3))
    struct.pack_into('<I', o, 0x238, rf(rng, 0.01, 2))
    struct.pack_into('<I', o, 0x23c, rf(rng, 100, 50000))
    struct.pack_into('<I', o, 0x24c, rf(rng, 0.05, 3))
    return o

XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(8)]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for i in range(n):
        o = make(rng)
        uc.mem_write(OBJ, bytes(o))
        anyw = rng.choice([0, 1, 1, 2, 3, rng.getrandbits(32)])
        for r in range(8): uc.reg_write(XR[r], rng.getrandbits(64))
        uc.reg_write(XR[0], OBJ)
        uc.reg_write(XR[1], anyw | (rng.getrandbits(32) << 32))
        uc.reg_write(UC_ARM64_REG_FPCR, 0)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x800759b0, STOP, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        after = uc.mem_read(OBJ, 0x600)
        out.write(struct.pack('<I', anyw) + bytes(o) + bytes(after[0x18:0x1c]) + bytes(after[0x390:0x420]))
        # (nothing else in the object may change)
        rest = bytearray(after); rest[0x18:0x1c] = o[0x18:0x1c]; rest[0x390:0x420] = o[0x390:0x420]
        assert bytes(rest) == bytes(o), 'f_800759b0 wrote outside +0x18 / +0x390..+0x41f'
    out.close()

main()
