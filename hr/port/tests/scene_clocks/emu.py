# Runs the engine's scene clock code under unicorn, on one scene per case: the set-up 0x80c7dbc0 (kind 0), the periods
# 0x80dd9190 (kind 1), the time scale 0x831f3200 (kind 2) and the advance 0x8034de54 with its wrap loops 0x8034ebfc
# (kind 3). Nothing is stubbed; each run stops where the clock code ends.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/scene_clocks/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, gate byte, flag, f32 step; the scene's words before and after (u32 x 15): flags, flags
# 3b18, time scale, frame step, the clocks (period, time) x 4, the step copies at +0x35c0, +0xd10, +0x1b30.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in (0x80dd9190, 0x831f3208):
    assert struct.unpack_from('<I', img, a - B)[0] == 0xd503237f
    struct.pack_into('<I', img, a - B, 0xd503201f)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
SCENE, OBJ, STK, END = 0x10000000, 0x10010000, 0x20000000, 0x30000000
uc.mem_map(SCENE, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
FIELDS = [0x3b14, 0x3b18, 0x3b3c, 0x3b40] + [0x3bd8 + 4 * i for i in range(8)] + [0x35c0, 0xd10, 0x1b30]
RANGES = ((0x80c7dbc0, 0x80c7dbd8), (0x80dd9190, 0x80dd91c0), (0x831f3200, 0x831f326c), (0x8034de54, 0x8034def8),
          (0x8034ebfc, 0x8034ec54))
# (instructions of other code that the range covers: 0x80c7dbc4 only runs along)
seen = set()
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: seen.add(a))

def bits(f): return struct.unpack('<I', struct.pack('<f', f))[0]
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    g = struct.unpack_from('<Q', img, 0x84c9e880 - B)[0]
    uc.mem_write(g, struct.pack('<Q', OBJ)); uc.mem_write(OBJ + 0x58, struct.pack('<Q', OBJ + 0x100))
    uc.mem_write(OBJ + 0x100, struct.pack('<Q', SCENE)); uc.mem_write(OBJ + 0x208, struct.pack('<Q', SCENE))
    for _ in range(n):
        kind = rng.choice([0, 1, 2, 3, 3, 3, 3, 3])
        gate, flag = rng.getrandbits(8), rng.getrandbits(32)
        step = rng.choice([1.0, 0.5, 2.0, 0.0, rng.uniform(0, 40), -rng.uniform(0, 5)])
        w = [rng.getrandbits(32), rng.getrandbits(32), bits(rng.choice([0.0, 1.0, rng.uniform(0, 3)])), rng.getrandbits(32)]
        for _ in range(4):
            p = rng.choice([120.0, 600.0, 3600.0, 216000.0, 0.0, -0.0, -5.0, rng.uniform(1, 50)])
            # (at the wrap's edge: the step takes the time to the period exactly, or past it several times)
            t = rng.choice([0.0, p - step, p, rng.uniform(0, abs(p) + 1), rng.uniform(0, 6) * abs(p)])
            w += [bits(p), bits(t)]
        w += [rng.getrandbits(32) for _ in range(3)]
        for o, v in zip(FIELDS, w): uc.mem_write(SCENE + o, struct.pack('<I', v))
        uc.mem_write(OBJ + 0x1000 + 0xe20, bytes([gate]))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_LR, END)
        uc.reg_write(UC_ARM64_REG_X19, SCENE)
        uc.reg_write(UC_ARM64_REG_X0, OBJ + 0x1000)
        uc.reg_write(UC_ARM64_REG_X1, OBJ + 0x200 if kind == 1 else flag)
        uc.reg_write(UC_ARM64_REG_S8, bits(step))
        if kind == 2 and not gate & 2:   # (leaves at once: the test of the gate only)
            uc.emu_start(0x831f3200, 0x831f412c)
            end = 0x831f412c
        else:
            start, end = {0: (0x80c7dbc0, 0x80c7dbd8), 1: (0x80dd9190, 0x80dd91c0), 2: (0x831f3200, 0x831f326c),
                          3: (0x8034de54, 0x8034dccc)}[kind]
            uc.emu_start(start, end, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == end
        after = [struct.unpack('<I', uc.mem_read(SCENE + o, 4))[0] for o in FIELDS]
        out.write(struct.pack('<3If15I15I', kind, gate, flag, step, *w, *after))
    out.close()
    total = [a for lo, hi in RANGES for a in range(lo, hi, 4)]
    print('coverage: %d / %d' % (sum(a in seen for a in total), len(total)), file=sys.stderr)

main()
