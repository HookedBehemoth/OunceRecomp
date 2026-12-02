# Runs the engine's texture SRT converter ubo_param_convert_texsrt 0x814ebe60 under unicorn: its mode table 0x8489a420
# and the Maya / 3ds Max / Softimage converters 0x814ec580 / 0x814ec640 / 0x814ec6f0, which read the sampled sin / cos
# table [g_84cb4dc8]. Writes the cases with the engine's results for host_libs.cpp. pacibsp / autibsp / retab patched
# over 0x814ebe60..0x814ec77c.
# Inputs, aimed at the texture matrices hr draws: the three modes; scales of 0, +-1, small, the game's (8, 14.8) and up
# to 100; angles at the quadrants, the game's 4.5727625 (the texsrt diagnostic), within +-2 pi, and up to +-1000 (the
# table's wrap); translations 0, small and up to +-100.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texsrt/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the source (mode u32, scale.xy, rotate, translate.xy: 0x18 bytes), the output (0x20 bytes, the
# region after the run), u32 the returned byte count.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x814ebe60, 0x814ec77c, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff):
        struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff:
        struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, END = 0x10000000, 0x20000000, 0x30000000
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
SRC, OUT = D, D + 0x100
ENTRY = 0x814ebe60


def angle(rng):
    k = rng.random()
    if k < 0.15:
        q = rng.randrange(-8, 9) * math.pi / 2
        return rng.choice([q, 4.572762489318848, -4.572762489318848, q + rng.uniform(-1e-3, 1e-3)])
    if k < 0.3:
        return rng.uniform(-1000.0, 1000.0)
    return rng.uniform(-2 * math.pi, 2 * math.pi)


def scale(rng):
    k = rng.random()
    if k < 0.2:
        return rng.choice([0.0, 1.0, -1.0, 8.0, 14.8, 0.5, 2.0])
    if k < 0.4:
        return rng.uniform(-100.0, 100.0)
    return rng.uniform(-4.0, 16.0)


def translate(rng):
    k = rng.random()
    if k < 0.3:
        return rng.choice([0.0, 0.5, -0.5, 1.0])
    if k < 0.5:
        return rng.uniform(-100.0, 100.0)
    return rng.uniform(-2.0, 2.0)


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        sx = scale(rng)
        sy = sx if rng.random() < 0.3 else scale(rng)
        src = struct.pack('<I5f', rng.randrange(3), sx, sy, angle(rng), translate(rng), translate(rng))
        uc.mem_write(D, bytes(0x200))
        uc.mem_write(SRC, src)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, OUT)
        uc.reg_write(UC_ARM64_REG_X1, SRC)
        uc.reg_write(UC_ARM64_REG_X2, 0)
        uc.reg_write(UC_ARM64_REG_X3, 0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(ENTRY, END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        ret = uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff
        out.write(src + bytes(uc.mem_read(OUT, 0x20)) + struct.pack('<I', ret))


main()
