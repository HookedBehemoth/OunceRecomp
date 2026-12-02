# Parts of the precomputed culling's update, cull_precomputed 0x82bde830, under unicorn on random objects. Kinds: 0 the
# previous boxes 0x82bdeef0..0x82bdef68, 1 the box search 0x82bdf4cc..0x82bdf800, 2 the lists' activation
# 0x82bdfccc..0x82be0114; 3 pcc_base_pos_add 0x82be02d0 with the position at +0x600. Logging stubs: the mutex calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/precomputed_boxes/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, s32 positions, u32 event, u32 grid, the region's 0x2000 bytes before, after; u32 log
# length, entries of 2 u32 (4 lock / 5 unlock, address).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK = 0x80000000, 0x10000000, 0x2000, 0x20000000
RANGES = [(0x82bdeef0, 0x82bdef68), (0x82bdf4cc, 0x82bdf800), (0x82bdfccc, 0x82be0114), (0x82be02d0, 0x30000000)]
COVER = [(0x82bdeef0, 0x82bdef68), (0x82bdf4cc, 0x82bdf800), (0x82bdfccc, 0x82bdff54), (0x82be02d0, 0x82be03dc)]
MGR, TABLE, BOXP, BOXES, POS, ACT, PREV, KEPT, CAND, ENTP, ENTRIES, SETS, GRID, BASEPOS = (
    0x0, 0x300, 0x380, 0x400, 0x600, 0x700, 0x780, 0x800, 0x900, 0xa00, 0xa80, 0xd00, 0x1000, 0x1200)
LOCK, UNLOCK = 0x83c62460, 0x83c62470
img = open('work/re/oot/export/image.bin', 'rb').read()
GRIDP = struct.unpack_from('<Q', img, 0x84c9f3e8 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(0x30000000, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
log, hits = [], set()
def on_mutex(uc, a, sz, ud):
    log.append((4 if a == LOCK else 5, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (LOCK, UNLOCK): uc.hook_add(UC_HOOK_CODE, on_mutex, begin=a, end=a)
for lo, hi in COVER: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    ids = [rng.getrandbits(64) for _ in range(6)]
    w(MGR + 0x48, rng.getrandbits(32)); w(MGR + 0x4c, rng.getrandbits(32))
    # the rings
    same = rng.random() < .6
    act = [rng.choice(ids) for _ in range(rng.randint(0, 5))]
    prev = rng.sample(act, len(act)) if same else [rng.choice(ids) for _ in range(rng.choice((len(act), rng.randint(0, 5))))]
    for o, arr, base in ((0x1c0, act, ACT), (0x1d8, prev, PREV), (0x1f0, [], KEPT)):
        cap = rng.choice((len(arr), 6, 8)) if arr else rng.choice((0, 1, 3, 8))
        first = rng.randrange(cap) if cap else 0
        q(MGR + o, D + base); w(MGR + o + 8, cap); w(MGR + o + 12, first); w(MGR + o + 16, len(arr))
        for i, v in enumerate(arr): q(base + 8 * ((first + i) % cap), v)
    q(MGR + 0x1b0, D + CAND); w(MGR + 0x1b8, rng.choice((0, 1, 2, 5, 12))); w(MGR + 0x1bc, rng.randint(0, 5))
    # the box table
    n = rng.choice((0, 1, 3, 6, 12))
    w(TABLE + 0x30, n); q(TABLE + 0x38, D + BOXP)
    for k in range(12):
        q(BOXP + 8 * k, D + BOXES + 0x20 * k)
        q(BOXES + 0x20 * k, rng.choice(ids))
        c = [rng.uniform(-40, 40) for _ in range(3)]; h = [rng.uniform(1, 25) for _ in range(3)]
        f(BOXES + 0x20 * k + 8, *(c[i] - h[i] for i in range(3)), *(c[i] + h[i] for i in range(3)))
    for k in range(10): f(POS + 12 * k, *(rng.uniform(-50, 50) for _ in range(3)))
    if rng.random() < .3: d[POS:POS + 12] = d[BOXES + 8:BOXES + 20]      # on a corner
    # the entries
    w(MGR + 0x190, rng.choice((0, 2, 4, 6, 6, 6))); q(MGR + 0x198, D + ENTP)
    order = rng.sample(range(6), 6)
    for k in range(6):
        e, t = ENTRIES + 0x50 * k, SETS + 0x50 * k
        q(ENTP + 8 * k, D + e); q(e + 0x40, ids[order[k]])
        w(e + 8, rng.choice((0x80000000, 0xfffffff6)) if rng.random() < .08 else rng.randint(0, 3))
        d[e + 0xc] = rng.getrandbits(1)
        q(e + 0x10, 0 if rng.random() < .05 else D + t)
    cap = rng.choice((1, 4, 8))
    count, first = rng.choice((0, cap, rng.randint(0, cap))), rng.randrange(cap)
    q(MGR + 0xf8, D + BASEPOS); w(MGR + 0x100, cap); w(MGR + 0x104, first); w(MGR + 0x108, count)
    near = struct.unpack_from('<3f', d, POS)
    for i in range(8): f(BASEPOS + 12 * i, *(v + rng.uniform(-.8, .8) * rng.choice((1, 1, 20)) for v in near))
    if rng.random() < .8: w(MGR + 0x48, rng.getrandbits(32) | 0x1000); w(MGR + 0x4c, rng.getrandbits(32) & ~0x100)
    w(GRID + 0xfc, rng.getrandbits(32))
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 6000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind, d = c % 4, make(rng)
        npos, event, grid = rng.choice((0, 1, 2, 3, 10)), rng.getrandbits(1), int(rng.random() < .8)
        uc.mem_write(D, d); log.clear()
        uc.mem_write(GRIDP, struct.pack('<Q', D + GRID if grid else 0))
        sp = STK + 0x8000
        # the base positions: a ring of 10 that starts at 0
        uc.mem_write(sp + 0x128, struct.pack('<Qiii', D + POS, 10, 0, npos))
        for r, v in ((UC_ARM64_REG_X19, D + MGR), (UC_ARM64_REG_X22, D + TABLE), (UC_ARM64_REG_X27, event), (UC_ARM64_REG_SP, sp),
                     (UC_ARM64_REG_X8, D + MGR + 0x1e4), (UC_ARM64_REG_X20, D + 0x1800)):
            uc.reg_write(r, v)
        if kind == 2: uc.reg_write(UC_ARM64_REG_X8, 0)
        if kind == 3:
            for r, v in ((UC_ARM64_REG_X0, D + MGR), (UC_ARM64_REG_X2, D + POS), (UC_ARM64_REG_X30, 0x30000000)): uc.reg_write(r, v)
        uc.emu_start(RANGES[kind][0], RANGES[kind][1], count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RANGES[kind][1], hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<IiII', kind, npos, event, grid) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<2I', *e) for e in log))
cover = {a for lo, hi in COVER for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
