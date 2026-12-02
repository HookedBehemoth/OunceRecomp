# Runs the engine's material parameter converters under unicorn: ubo_param_convert_srt2d 0x814ebbc0,
# ubo_param_convert_srt3d 0x814ebc50 and ubo_param_convert_texsrt 0x814ebe60 (its mode table 0x8489a420 and the
# mode 0..2 converters 0x814ec580 / 0x814ec640 / 0x814ec6f0, all reading the sampled sin / cos table [g_84cb4dc8]),
# and writes the cases with the engine's results for host_libs.cpp. pacibsp / autibsp / retab patched over
# 0x814ebae0..0x814ec77c.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/param_convert/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind (0 srt2d, 1 srt3d, 2 texsrt), the source (0x24 bytes), the output (0x30 bytes, the
# region after the run), u32 the returned byte count.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x814ebae0, 0x814ec77c, 4):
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
ENTRY = {0: 0x814ebbc0, 1: 0x814ebc50, 2: 0x814ebe60}


def angle(rng):
    k = rng.random()
    if k < 0.1:
        return rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2, 2 * math.pi, 4.572762489318848])
    if k < 0.2:
        return rng.uniform(-100.0, 100.0)
    return rng.uniform(-2 * math.pi, 2 * math.pi)


def value(rng):
    k = rng.random()
    if k < 0.1:
        return rng.choice([0.0, 1.0, -1.0, 0.5])
    if k < 0.2:
        return rng.uniform(-100.0, 100.0)
    return rng.uniform(-4.0, 4.0)


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        kind = rng.randrange(3)
        if kind == 0:   # Srt2d: scale.xy, rotate, translate.xy
            src = struct.pack('<5f', value(rng), value(rng), angle(rng), value(rng), value(rng))
        elif kind == 1:  # Srt3d: scale.xyz, rotate.xyz, translate.xyz
            src = struct.pack('<9f', value(rng), value(rng), value(rng), angle(rng), angle(rng), angle(rng),
                              value(rng), value(rng), value(rng))
        else:            # TexSrt: mode 0..2, scale.xy, rotate, translate.xy
            src = struct.pack('<I5f', rng.randrange(3), value(rng), value(rng), angle(rng), value(rng), value(rng))
        src = src + bytes(0x24 - len(src))
        uc.mem_write(D, bytes(0x200))
        uc.mem_write(SRC, src)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, OUT)
        uc.reg_write(UC_ARM64_REG_X1, SRC)
        uc.reg_write(UC_ARM64_REG_X2, 0)
        uc.reg_write(UC_ARM64_REG_X3, 0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(ENTRY[kind], END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        ret = uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff
        out.write(struct.pack('<I', kind) + src + bytes(uc.mem_read(OUT, 0x30)) + struct.pack('<I', ret))


main()
