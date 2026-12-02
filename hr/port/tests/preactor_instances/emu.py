# Parts of the pre-actors' instance records, actor_preactor_render_update 0x83b0a9e0, under unicorn on random placements.
# Kinds: 0 the draw bit 0x83b0b914..0x83b0b95c (with 0x83b0b96c..0x83b0bb98), 1 the matrix and the scale
# 0x83b0bc34..0x83b0bcd8 (with 0x83b0bd48..0x83b0beec). Logging stubs: the mutex calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_instances/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 parent list; the region's 0x3000 bytes before, after; u32 log length, entries of 2 u32.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK = 0x80000000, 0x10000000, 0x3000, 0x20000000
RUN = {0: (0x83b0b914, 0x83b0b95c), 1: (0x83b0bc34, 0x83b0bcd8)}
SPANS = [(0x83b0b914, 0x83b0b95c), (0x83b0b96c, 0x83b0ba40), (0x83b0ba9c, 0x83b0bb9c), (0x83b0bc34, 0x83b0bcd8), (0x83b0bd48, 0x83b0bed0), (0x83b0bed8, 0x83b0bef0)]
R, SLOTS, INFOS, RINFOS, MGR, LARR, NAMES, SETP, REC, PAIR, PARENTS, ENTRIES, OBJ = (
    0x0, 0x800, 0x1000, 0x1400, 0x1600, 0x1a00, 0x1c00, 0x1c80, 0x1d00, 0x1e00, 0x1e80, 0x1f00, 0x2000)
NS = 8
LOCK, UNLOCK = 0x83c62460, 0x83c62470
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, SIZE); uc.mem_map(STK, 0x10000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
uc.mem_write(0x84eb1940, struct.pack('<Q', D + MGR))
log, hits = [], set()
def on_mutex(uc, a, sz, ud):
    log.append((1 if a == LOCK else 2, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (LOCK, UNLOCK): uc.hook_add(UC_HOOK_CODE, on_mutex, begin=a, end=a)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    def p(o, v, null=0.0): q(o, 0 if rng.random() < null else D + v)
    for k in range(4):
        i, ri = INFOS + 0x100 * k, RINFOS + 0x80 * k
        w(i + 0x10, rng.choice((k, k, 1))); w(i + 0xbc, rng.getrandbits(32) | (0x20000 if rng.random() < .6 else 0))
        f(i + 0xb0, *(rng.uniform(.2, 4) for _ in range(3)))
        w(ri + 0x3c, rng.getrandbits(32) | (0x10000 if rng.random() < .5 else 0))
    for k in range(NS):
        s, t = SLOTS + 0x100 * k, rng.randrange(4)
        f(s + 0x18, *(rng.uniform(-500, 500) for _ in range(3))); f(s + 0x24, *(rng.uniform(-1, 1) for _ in range(9)))
        f(s + 0x48, *(rng.uniform(.1, 3) for _ in range(3)))
        p(s + 0x58, INFOS + 0x100 * t); p(s + 0x68, RINFOS + 0x80 * t, .1)
        w(s + 0x98, rng.getrandbits(32) & ~0x800f83 | 0x800 if rng.random() < .8 else rng.getrandbits(32))
        struct.pack_into('<h', d, s + 0xac, rng.choice((-1, 0, 1, 2, 3, 4, 9)))
        w(s + 0xf4, rng.choice((0x7fffffff, 0, 1, 2, 3)))
    for k, name in enumerate((b'Reference\0', b'Refer\0', b'ReferencX\0', b'StackInfo\0')): d[NAMES + 16 * k:NAMES + 16 * k + len(name)] = name
    p(MGR + 0x260, MGR + 0x10); w(MGR + 0x30, 8); p(MGR + 0x38, LARR)
    for k in range(8):
        l = LARR + 0x20 * k
        w(l + 4, rng.getrandbits(1) << 31 | (k + 1 if k < 7 and rng.random() < .7 else 0x7fffffff))
        p(l + 8, SLOTS + 0x100 * rng.randrange(NS), .1)
        name = rng.choice((0, 0, 0, 1, 2, 3))
        q(l + 0x18, rng.choice((0x83cdbf46, D + NAMES)) if name == 0 else D + NAMES + 16 * name)
    # the collected placements, sorted as the engine sorts them
    n = rng.choice((0, 1, 2, NS, NS, 5))
    def key(k): return struct.unpack_from('<I', d, struct.unpack_from('<Q', d, SLOTS + 0x100 * k + 0x58)[0] - D + 0x10)[0], k
    for i, k in enumerate(sorted(rng.sample(range(NS), n), key=key, reverse=True)): p(SETP + 8 * i, SLOTS + 0x100 * k)
    w(R + 0x5c8, n); p(R + 0x5d0, SETP)
    p(PAIR + 8, REC)
    w(PARENTS + 0x28, rng.choice((0, 2, 4))); p(PARENTS + 0x30, ENTRIES)
    for k in range(4):
        o = OBJ + 0x200 * k
        p(ENTRIES + 0x20 * k, o, .2)
        for m in (0xe8, 0x1a8): f(o + m, *(rng.uniform(-2, 2) if c < 3 else rng.uniform(-300, 300) for r in range(3) for c in range(4)))
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 4000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind, d, parents = c % 2, make(rng), int(rng.random() < .8)
        uc.mem_write(D, d); log.clear()
        sp = STK + 0x8000
        uc.mem_write(sp, struct.pack('<Q', 0) * 32); uc.mem_write(sp + 0x50, struct.pack('<Q', D + R))
        uc.mem_write(sp + 0x7a0, struct.pack('<Q', D + PAIR))      # [x29 - 0x60], the pair
        for r, v in ((UC_ARM64_REG_X22, D + SLOTS), (UC_ARM64_REG_X24, D + SLOTS), (UC_ARM64_REG_X25, D + REC), (UC_ARM64_REG_X15, D + PAIR),
                     (UC_ARM64_REG_X9, 0x800f83), (UC_ARM64_REG_X27, (D + PARENTS if parents else 0) if kind else 0),
                     (UC_ARM64_REG_SP, sp), (UC_ARM64_REG_X29, sp + 0x800)): uc.reg_write(r, v)
        uc.emu_start(*RUN[kind], count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RUN[kind][1], hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<2I', kind, parents) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<2I', *e) for e in log))
cover = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
