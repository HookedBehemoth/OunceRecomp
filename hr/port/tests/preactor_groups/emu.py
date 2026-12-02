# The sort and the grouping of the collected placements, actor_preactor_render_update 0x83b0a9e0, its part
# 0x83b0b1e8..0x83b0b50c, under unicorn on random placements. The mutex call inside is skipped.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_groups/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region's 0x4000 bytes before, after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK = 0x80000000, 0x10000000, 0x4000, 0x20000000
START, STOP, UNLOCK = 0x83b0b1e8, 0x83b0b50c, 0x83c62470
R, SLOTP, SLOTS, INFOS, GROUPP, GROUPS = 0x0, 0x700, 0x800, 0x2800, 0x3000, 0x3100
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, SIZE); uc.mem_map(STK, 0x10000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
def skip(uc, a, sz, ud): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, skip, begin=UNLOCK, end=UNLOCK)
hits = set()
uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=START, end=STOP - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    n = rng.choice((0, 1, 2, 3, rng.randint(4, 30), 30))
    w(R + 0x5c8, n); w(R + 0x5cc, 30); q(R + 0x5d0, D + SLOTP)
    types = rng.sample(range(0x10000), 8)
    for k in range(8): w(INFOS + 0x100 * k + 0x10, types[k] if rng.random() < .9 else types[0])
    ntypes, parents = rng.randint(1, 8), rng.random()
    for i, k in enumerate(rng.sample(range(30), 30)):
        s = SLOTS + 0x100 * k
        q(SLOTP + 8 * i, D + s); q(s + 0x58, D + INFOS + 0x100 * rng.randrange(ntypes))
        struct.pack_into('<h', d, s + 0xac, rng.randint(0, 100) if rng.random() < parents else -1)
    ng = rng.randint(0, 6)
    w(R + 0x5d8, ng); w(R + 0x5dc, rng.choice((8, 12, 12, max(ng, 1)))); q(R + 0x5e0, D + GROUPP)
    for i in range(12): q(GROUPP + 8 * i, D + GROUPS + 8 * i)
    for i in range(ng, 20): q(GROUPS + 8 * i, D + GROUPS + 8 * (i + 1) if i < 19 else 0)
    q(R + 0x5e8, D + GROUPS + 8 * ng)
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 3000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        d = make(rng)
        uc.mem_write(D, d)
        for r, v in ((UC_ARM64_REG_X28, D + R), (UC_ARM64_REG_SP, STK + 0x4000), (UC_ARM64_REG_X29, STK + 0x8000)): uc.reg_write(r, v)
        uc.emu_start(START, STOP, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(d + bytes(uc.mem_read(D, SIZE)))
cover = set(range(START, STOP, 4))
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
