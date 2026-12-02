# The frame's first step's parts under unicorn on a random pipeline: the queue build's start f_8035cb60 and the post frame
# f_8035c700 (the views' turns, the tone settings). Logging stubs: none (the two item walks f_835b2890 / f_835b2a90 return
# at once: they keep nothing).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/frame_begin_parts/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 which, u32 flags, u64 override; the region's 0x9000 bytes before, after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x9000, 0x20000000, 0x30000000
RANGES = ((0x8035cb60, 0x8035cc70), (0x8035c700, 0x8035c934))
L, OPT, DEF, CFG, OBJ, OVR, ENT, TURN = 0x0, 0x4000, 0x5000, 0x6200, 0x6300, 0x6500, 0x6600, 0x8200
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in RANGES:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
for a in (0x835b2890, 0x835b2a90): struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
hits = set()
for lo, hi in RANGES:
    uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)
    uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: uc.emu_stop(), begin=END, end=END)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v)
    def w(o, v): struct.pack_into('<I', d, o, v)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def p(o, v, null=0): q(o, 0 if rng.random() < null else D + v)
    q(L + 0x3270, D + L); p(L + 0x168, OPT); p(L + 0x1b60, DEF); p(L + 0x1b70, CFG)
    p(L + 0x3b70, OBJ, .5); p(L + 0x3b78, OBJ, .3)
    d[OBJ + 0x10c] |= rng.choice((0, 1, 2, 3, 3, 3))
    for o in (0x680, 0x6a0, 0x6c0):
        if rng.random() < .7: d[OPT + o] = rng.getrandbits(1)
    w(L + 0x1b80, rng.randint(0, 5)); p(L + 0x1b88, TURN); d[L + 0x1b91] = rng.choice((0, 1, 2, 3, 4, 200))
    for k in range(5):
        if rng.random() < .5: q(TURN + 0x278 * k, 0)
        d[TURN + 0x278 * k + 0x271] = rng.choice((0xff, 0, 1, 2, 3, rng.getrandbits(8)))
    d[DEF + 0x9a0] = rng.choice((1, 1, 1, 1, 0, 2)); d[L + 0x27c0] = rng.choice((1, 1, 1, 1, 0, 2))
    f(L + 0x29f8, rng.choice((1., .5, 2., 0., -1., 1e-40, float('nan'))))
    w(OVR + 8, rng.randint(0, 3)); p(OVR + 0x10, ENT); w(OVR + 0x18, rng.choice((0, 1, 2, 3, 0x80000000)))
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 4000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        d, which, flags, override = make(rng), c % 2, rng.getrandbits(16), rng.choice((0, D + OVR, D + OVR))
        uc.mem_write(D, d)
        x0 = D + L + (0x31f8 if which == 0 else 0x1b58)
        for r, v in ((UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, flags if which == 0 else override),
                     (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        uc.emu_start(RANGES[which][0], END, count=10000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<2IQ', which, flags, override) + d + bytes(uc.mem_read(D, SIZE)))
cover = {a for lo, hi in RANGES for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
