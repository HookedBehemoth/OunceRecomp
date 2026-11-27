# Runs the engine's model_shape_item_count 0x80517330, model_shape_item_get 0x80517340 and model_shape_item_get_b
# 0x835ba2e0 under unicorn on random units (h+0xf4, an item array at +0x158 read at k in [-16, 16]) and writes the
# cases with the engine's results for host.cpp. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/shape_item_getters/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FNS = (0x80517330, 0x80517340, 0x835ba2e0)
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
OBJ, RET = 0x100000, 0x200000
uc.mem_map(OBJ, 0x1000); uc.mem_map(RET, 0x1000)
U, ARR = OBJ, OBJ + 0x800          # the array's middle: k in [-16, 16]
W = 16

def call(fn, x0, x1):
    uc.reg_write(UC_ARM64_REG_X0, x0); uc.reg_write(UC_ARM64_REG_X1, x1); uc.reg_write(UC_ARM64_REG_X30, RET)
    uc.ctl_flush_tb()
    uc.emu_start(fn, RET, count=100)
    assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        count = rng.getrandbits(16)
        hi = rng.getrandbits(32)                  # the bits above +0xf4's half: not read
        words = [rng.getrandbits(64) for _ in range(2 * W + 1)]
        k = rng.randrange(-W, W + 1)
        kreg = (k & 0xffffffff) | (rng.getrandbits(32) << 32)   # w1: the upper half not read
        uc.mem_write(U + 0xf4, struct.pack('<HH', count, hi & 0xffff))
        uc.mem_write(U + 0x158, struct.pack('<Q', ARR))
        uc.mem_write(ARR - 8 * W, struct.pack('<%dQ' % len(words), *words))
        r = [call(FNS[0], U, 0) & 0xffffffff, call(FNS[1], U, kreg), call(FNS[2], U, kreg)]
        out.write(struct.pack('<Hi', count, k) + struct.pack('<%dQ' % len(words), *words) + struct.pack('<IQQ', *r))

main()
