# Runs two pure spans of pass_sun_shadow_cascade 0x8028f980 under unicorn and writes the cases with the engine's
# results for host.cpp: the view size and bounds 0x8028f9e8..0x8028fa88 (w8 = the slice, T+0x70 / +0x90 the size;
# out: T+0x6f0..+0x707) and the scissor rectangle 0x8028fb54..0x8028fc58 (s9 / s8 the view size, x20+0x1d0 the
# margin, x23 / x22 the record pairs; out: sp+0x18..+0x27). Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/cascade_target/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
T, REC, STK = 0x100000, 0x200000, 0x400000
for a in (T, REC, STK):
    uc.mem_map(a, 0x10000)
SP = STK + 0x8000

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x4f000000, 0xcf000000, 0x4effffff, 0xcf000001, 0x3f000000, 0xbf000000, 0x3f800000, 0xbf800000]
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, lo, hi):
    r = rng.random()
    if r < 0.1: return rng.choice(SPECIAL)
    if r < 0.13: return rng.getrandbits(32)
    if r < 0.2: return fb(float(rng.randint(-3000, 3000)))
    if r < 0.25: return fb(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-30, 40))
    return fb(rng.uniform(lo, hi))
def ri(rng):
    r = rng.random()
    if r < 0.1: return rng.choice([0, -1, 0x7fffffff, -0x80000000, 1, 0x1000000, 0x1000001])
    return rng.randint(-100, 8192)

def run(start, end):
    uc.ctl_flush_tb()
    uc.emu_start(start, end)
    assert uc.reg_read(UC_ARM64_REG_PC) == end, (hex(start), hex(uc.reg_read(UC_ARM64_REG_PC)))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 100000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        slice_ = rng.choice([0, 0, 1, 2, 3, 7, 0xff, rng.getrandbits(32)])
        w, h = ri(rng), ri(rng)
        uc.mem_write(T + 0x70, struct.pack('<i', w)); uc.mem_write(T + 0x90, struct.pack('<i', h))
        uc.mem_write(T + 0x6f0, b'\xaa' * 0x18)
        uc.reg_write(UC_ARM64_REG_X20, T); uc.reg_write(UC_ARM64_REG_X8, slice_)
        uc.reg_write(UC_ARM64_REG_X29, SP + 0x100); uc.reg_write(UC_ARM64_REG_SP, SP)
        run(0x8028f9e8, 0x8028fa88)
        view = bytes(uc.mem_read(T + 0x6f0, 0x18))
        # the scissor span: its own random view size (the floats s9 / s8) besides the above
        s9, s8, m = rf(rng, 0, 4096), rf(rng, 0, 4096), rf(rng, -4, 16)
        rec = [rf(rng, -0.5, 1.5) for _ in range(2)] + [rf(rng, -0.5, 1.5) for _ in range(2)]
        uc.mem_write(T + 0x1d0, struct.pack('<I', m))
        uc.mem_write(REC, struct.pack('<II', rec[0], rec[1])); uc.mem_write(REC + 0x100, struct.pack('<II', rec[2], rec[3]))
        uc.reg_write(UC_ARM64_REG_X23, REC); uc.reg_write(UC_ARM64_REG_X22, REC + 0x100)
        uc.reg_write(UC_ARM64_REG_X24, 0); uc.reg_write(UC_ARM64_REG_X25, T + 0x2000)
        uc.reg_write(UC_ARM64_REG_V9, s9); uc.reg_write(UC_ARM64_REG_V8, s8)
        uc.mem_write(SP + 0x10, b'\xaa' * 0x20)
        run(0x8028fb54, 0x8028fc58)
        rect = bytes(uc.mem_read(SP + 0x18, 0x10))
        out.write(struct.pack('<Iii', slice_ & 0xffffffff, w, h)); out.write(view)
        out.write(struct.pack('<IIIIIII', s9, s8, m, *rec)); out.write(rect)
    out.close()

main()
