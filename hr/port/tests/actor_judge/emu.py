# The actor judges under unicorn on random objects. Kinds: 0 actor_display_judge 0x8036e940, 1 actor_presence_judge
# 0x800bca80, 2 actor_presence_distance 0x800bcd80, 3 actor_slot_preactor_bind 0x83b044d0, 4 pcc_hash_hidden 0x800db740,
# 5 actor_judge_point_set 0x83218680, 6 actor_judge_point_get 0x8036c550. actor_display_radius_scale 0x8036d9b0,
# actor_point_distance_test 0x8036d850, f_8036e740 and gamedata_get_bool 0x8022d9c0 run from the image.
# Logging stubs: slot_presence_notify, f_80713fd0, f_83b04fc0, the mutex calls; f_800b2720 (the expression of a name
# hash) and f_8036dc10 (the area test) return the case's value.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/actor_judge/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 margin, u32 area argument, s32 index, u32 result, u32 expression found, value,
# u32 area result, the region's 0x5000 bytes before, after; u32 log length, entries of 3 u32 (id, address, word).
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x5000, 0x20000000, 0x30000000
FN = [0x8036e940, 0x800bca80, 0x800bcd80, 0x83b044d0, 0x800db740, 0x83218680, 0x8036c550]
SPANS = [(0x8036e940, 0x8036fdb8), (0x800bca80, 0x800bcd80), (0x800bcd80, 0x800bdaa0), (0x83b044d0, 0x83b045e8),
         (0x800db740, 0x800db968), (0x83218680, 0x83218700), (0x8036c550, 0x8036c5b0)]
EXTRA = [(0x8036d850, 0x8036d9a8), (0x8036d9b0, 0x8036db40), (0x8036e740, 0x8036e940), (0x8022d9c0, 0x8022db30)]
# the region
(J, SLOT, INFO, ROW, PARAM, RINFO, STR, MGR, LINKS, SETS, HIDE, BOXES, GTAB, GREC, SAVE, OUT, ENTRIES, EVENT, LARR,
 TARGETS, WORLD, WOBJ, WVT, WHOLD, GD) = (
    0x0, 0x100, 0x200, 0x300, 0x400, 0x480, 0x500, 0x600, 0x800, 0xb00, 0x1000, 0x1600, 0x1780, 0x1800, 0x1900, 0x1a00,
    0x1a80, 0x1b80, 0x1c00, 0x1d00, 0x2300, 0x2900, 0x3700, 0x3780, 0x3800)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in SPANS + EXTRA:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
SHOWN, HIDDEN, RESET, EXPR, AREA = 0x80711ce0, 0x80713fd0, 0x83b04fc0, 0x800b2720, 0x8036dc10
LOCK, UNLOCK = 0x83c62460, 0x83c62470
def gq(a): return struct.unpack_from('<Q', img, a - B)[0]
WORLDP, GDP, MGRP, LINKP, EVENTP = (gq(a) for a in (0x84c9e898, 0x84c9e180, 0x84ca0980, 0x84c9e238, 0x84c9e090))
MODEFN = gq(0x84cacff0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
for p, v in ((WORLDP, WORLD), (GDP, GD), (MGRP, MGR), (LINKP, LINKS), (EVENTP, EVENT)): uc.mem_write(p, struct.pack('<Q', D + v))
st = {}
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def on_stub(uc, a, sz, ud):
    r = None
    if a == SHOWN: st['log'].append((1, x(0) & 0xffffffff, 0))
    elif a == HIDDEN: st['log'].append((2, x(0) & 0xffffffff, 0))
    elif a == RESET: st['log'].append((3, x(0) & 0xffffffff, struct.unpack('<I', uc.mem_read(x(1), 4))[0]))
    elif a == LOCK: st['log'].append((4, x(0) & 0xffffffff, 0))
    elif a == UNLOCK: st['log'].append((5, x(0) & 0xffffffff, 0))
    elif a == EXPR:
        st['log'].append((6, x(2) & 0xffffffff, 0))
        if st['efound']: uc.mem_write(x(1), bytes([st['evalue']]))
        r = st['efound']
    elif a == AREA: r = st['area']
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (SHOWN, HIDDEN, RESET, LOCK, UNLOCK, EXPR, AREA): uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
hits = set()
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

HASHES = [0x91d23958400ff1b9, 0xb3b35910830a7a39, 0x084605cd93612695, 0x39d722343a4a5761, 0x3d26c2653580ccd7,
          0xbdc498f0b697e4fd, 0xd96d392bfe06391f, 0xe13465e8025641b1, 0xeed3f3ccb08202ab, 0x297d1f5578fa3632,
          0x38948616355060a4, 0x6df24fd8024a31a9, 0x6e921180739f3878, 0x37ecab662853c6c8]
NAMES = [b'StackInfo\0', b'Reference\0', b'Refer\0', b'StackInfoX\0', b'ReferencX\0', b'\0']

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def h(o, v): struct.pack_into('<H', d, o, v & 0xffff)
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    def p(o, v, null=0.0): q(o, 0 if rng.random() < null else D + v)
    def bits(n, chance, rest=0.1): return sum(1 << b for b in range(n) if rng.random() < chance.get(b, rest))
    # the world's mode
    p(WORLD + 0x578, WOBJ); p(WOBJ, WVT); q(WVT + 0x38, MODEFN); p(WOBJ + 0xd48, WHOLD)
    w(WHOLD + 0x40, rng.choice((0, 1, 2, 2, 3)))
    # the judge
    pos = [rng.uniform(-100, 100) for _ in range(3)]
    reach = rng.choice((20, 60, 200))
    for k in range(14):
        if rng.random() < 0.5: w(J + 0x10 + 12 * k, 0x7fc00000)
        else: f(J + 0x10 + 12 * k, *(pos[i] + rng.uniform(-reach, reach) * (0.15 if i == 1 else 1) for i in range(3)))
    p(J + 0xc8, HIDE, 0.4)
    d[J + 0xe8] = rng.choice((0, 0, 0, 0, 1, 2)); d[J + 0xe9] = rng.getrandbits(8)
    # the placement
    names = [rng.getrandbits(32) | 1 for _ in range(5)]
    w(SLOT + 0xc, rng.choice((0, 0, names[0], names[1], names[4])))
    if rng.random() < 0.4: w(SLOT + 0x10, 0x7fc00000)
    else: f(SLOT + 0x10, rng.uniform(-20, 20))
    w(SLOT + 0x14, bits(32, {0: .3, 1: .5, 2: .35, 3: .35, 7: .3}))
    f(SLOT + 0x18, *pos)
    f(SLOT + 0x48, *(rng.choice((1.0, rng.uniform(.1, 3), rng.uniform(1, 150))) for _ in range(3)))
    p(SLOT + 0x58, INFO)
    hh = rng.choice((0, 0x123456789abcdef, 0x55, rng.choice(HASHES), rng.choice(HASHES), rng.choice(HASHES), rng.getrandbits(64)))
    q(SLOT + 0x88, hh)
    w(SLOT + 0x98, bits(32, {1: .25, 12: .3, 13: .3, 14: .5, 15: .3, 19: .3, 11: .4, 22: .08, 23: .08, 2: .08}))
    h(SLOT + 0x9c, bits(16, {1: .3, 2: .3, 3: .1, 4: .3, 6: .12, 12: .3}))
    # the links: 8, between the placement and three targets
    p(LINKS + 0x260, LINKS + 0x10); w(LINKS + 0x10 + 0x20, rng.choice((8, 8, 8, 4))); p(LINKS + 0x10 + 0x28, LARR)
    for k, name in enumerate(NAMES): d[STR + 0x20 + 0x10 * k:STR + 0x20 + 0x10 * k + len(name)] = name
    for k in range(8):
        l = LARR + 0x20 * k
        w(l, rng.choice((0x7fffffff, k + 1 if k < 7 else 0x7fffffff)))
        w(l + 4, (rng.getrandbits(1) << 31) | rng.choice((0x7fffffff, k + 1 if k < 7 else 0x7fffffff)))
        src = rng.choice((SLOT, SLOT, SLOT, TARGETS, TARGETS + 0x200))
        p(l + 8, src, 0.1 if src != SLOT else 0)
        p(l + 0x10, TARGETS + 0x200 * rng.randrange(3), 0.1)
        name = rng.choice((0, 0, 0, 1, 1, 2, 3, 4, 5))
        q(l + 0x18, rng.choice((D + STR + 0x20 + 0x10 * name, 0x83e068d5 if name == 0 else 0x83cdbf46 if name == 1 else D + STR + 0x20 + 0x10 * name)))
    for k in range(3):
        t = TARGETS + 0x200 * k
        w(t + 0xc, rng.choice((0, names[0], names[1], names[2])))
        w(t + 0x14, bits(32, {0: .3, 1: .5, 8: .15}))
        w(t + 0x98, bits(32, {0: .03, 1: .2, 7: .03, 8: .03, 9: .03, 10: .03, 21: .1, 23: .03}))
    w(SLOT + 0xf0, rng.choice((0x7fffffff, 0, 1, 2))); w(SLOT + 0xf4, rng.choice((0x7fffffff, 0, 1, 2)))
    # info, row, param
    p(INFO, PARAM, 0.2)
    w(INFO + 0xbc, bits(32, {0: .3, 7: .25, 8: .25, 15: .4, 17: .25, 18: .3, 20: .2, 3: .2}))
    h(INFO + 0xc0, rng.getrandbits(2))
    p(INFO + 0xc8, ROW, 0.15)
    d[STR] = 0x41; d[STR + 1] = 0
    p(INFO + 0xa0, STR + rng.choice((0, 1, 1)))
    p(ROW + 0x58, STR + rng.choice((0, 1, 1))); p(ROW + 0x78, STR + rng.choice((0, 1, 1)))
    w(ROW + 0x80, rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, rng.getrandbits(32))))
    f(ROW + 0x88, rng.choice((-1.0, 0.0, rng.uniform(0, 60), rng.uniform(0, 60))))
    w(ROW + 0x8c, rng.choice((0, 1, 1, 2, 3, rng.randint(0, 12), rng.getrandbits(32))))
    f(ROW + 0x94, rng.choice((-1.0, 0.0, rng.uniform(0, 30), rng.uniform(0, 30))))
    f(ROW + 0xa8, rng.choice((-1.0, rng.uniform(0, 1), rng.uniform(0, 60), rng.uniform(0, 60), rng.uniform(0, 60))))
    w(ROW + 0xac, rng.choice((0, 1, 2, 3, 4, 5, 8, 9, rng.randint(0, 12), rng.getrandbits(32))))
    if rng.random() < 0.08:   # (a scale past the first scale type's limit, on a radius where the limit shows)
        w(INFO + 0xbc, 0); p(INFO + 0xc8, ROW); w(ROW + 0x80, 0); f(SLOT + 0x48, rng.uniform(95, 150), 1, 1); f(ROW + 0xa8, rng.uniform(.2, .6))
    w(PARAM + 0x58, rng.choice((0, 0, 0, 1, 2, 3, rng.getrandbits(32))))
    f(PARAM + 0x64, rng.choice((0.0, 0.0, -1.0, rng.uniform(0, 20))))
    # the precomputed culling
    w(MGR + 0x48, rng.getrandbits(32) | (0x1003 if rng.random() < .85 else 0))
    w(MGR + 0x4c, (rng.getrandbits(32) | 0x40) & ~0x180 if rng.random() < .8 else rng.getrandbits(32))
    w(MGR + 0x50, 5 if rng.random() < .9 else rng.randint(0, 6))
    w(MGR + 0x1d0, rng.choice((0, 1, 2, 3)))
    w(MGR + 0x190, rng.choice((0, 1, 2, 3, 4, 4)))
    p(MGR + 0x198, ENTRIES)
    for k in range(4):
        e, t = ENTRIES + 0x40 + 0x20 * k, SETS + 0x100 * k
        p(ENTRIES + 8 * k, e)
        w(e + 8, rng.choice((0, 1, 5, 0x80000000, 0xffffffff)) if rng.random() < .3 else rng.randint(0, 3))
        d[e + 0xc] = rng.choice((0, 1, 1, 1, 2))
        p(e + 0x10, t, 0.1)
        size = rng.choice((0, 1, 3, 7))
        p(t + 0x40, t + 0x60); p(t + 0x48, 0, 0.15); w(t + 0x54, size)
        slots = [0] * 8
        if size:
            for v in [rng.choice((0, hh, hh, rng.getrandbits(64))) for _ in range(rng.randint(0, size))]:
                i = v % size
                while slots[i]: i = (i + 1) % size
                slots[i] = v
            if rng.random() < .15: slots[:size] = [rng.getrandbits(64) | 1 for _ in range(size)]
        for i in range(8): q(t + 0x60 + 8 * i, slots[i])
    # the hide boxes
    w(HIDE + 0x578, 4); w(HIDE + 0x57c, rng.randint(0, 3)); w(HIDE + 0x580, rng.choice((0, 1, 2, 4)))
    p(HIDE + 0x570, BOXES)
    for k in range(4):
        p(BOXES + 8 * k, BOXES + 0x20 + 0x30 * k)
        ext = rng.choice((10, 100, 400))
        for r in range(3):
            row = [0.0] * 4
            row[r], row[3] = 1 / ext, -(pos[r] + rng.uniform(-.8, .8) * ext) / ext
            f(BOXES + 0x20 + 0x30 * k + 16 * r, *row)
    # game data: the flag table and the save table
    cap = rng.choice((0, 1, 5, 7))
    ents = {}
    for name in names[:rng.randint(0, 4)]:
        if len(ents) >= cap: break
        i = name % cap
        while i in ents: i = (i + 1) % cap
        ents[i] = name
    for i in range(8):
        w(GTAB + 8 * i, ents.get(i, 0)); w(GTAB + 8 * i + 4, rng.choice((i, i, 9)))
    p(GD + 0x20, GTAB, .1); w(GD + 0x2c, cap); w(GD + 0x10, 5); p(GD + 0x18, GREC)
    for i in range(5): d[GREC + 0x18 * i + 0x16] = rng.getrandbits(1)
    q(GD + 0x80, 0); w(GD + 0x8c, 0)
    w(GD + 0xc58, rng.choice((0, 1, 2, 3, 6))); p(GD + 0xc60, SAVE)
    for i, k in enumerate(sorted(hh if i < 2 and rng.random() < .5 else rng.getrandbits(64) for i in range(6))):
        q(SAVE + 16 * i, k); d[SAVE + 16 * i + 0xc] = rng.choice((0, 1, 1, 2))
    q(EVENT + 0x68, 0 if rng.random() < .8 else 1)
    if rng.random() < 0.1: w(OUT, 0x7fc00000)
    else: f(OUT, *(rng.uniform(-9, 9) for _ in range(3)))
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 8000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
KINDS = [0, 0, 0, 0, 1, 1, 2, 2, 3, 4, 5, 6]
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind = KINDS[c % len(KINDS)]
        d = make(rng)
        margin = rng.choice((0.0, 0.0, rng.uniform(-30, 30)))
        area, index = rng.getrandbits(2), rng.randint(0, 8)
        st.update(log=[], efound=rng.randint(0, 1), evalue=rng.randint(0, 1), area=rng.randint(0, 1))
        uc.mem_write(D, d)
        uc.mem_write(0x84e8c938, struct.pack('<Q', 0 if rng.random() < .3 else D))
        hasarea = struct.unpack('<Q', uc.mem_read(0x84e8c938, 8))[0] != 0
        args = {0: (J, SLOT), 1: (J, SLOT), 2: (J, SLOT, SLOT + 0x18), 3: (SLOT, INFO, RINFO), 4: (MGR,), 5: (J + 8, OUT),
                6: (J + 8, OUT)}[kind]
        for i, a in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, D + a)
        if kind == 2:
            uc.reg_write(UC_ARM64_REG_V0, struct.unpack('<I', struct.pack('<f', margin))[0]); uc.reg_write(UC_ARM64_REG_X3, area)
        if kind == 3 and rng.random() < .05: uc.reg_write(UC_ARM64_REG_X1, 0); index = -1
        if kind == 4: uc.reg_write(UC_ARM64_REG_X1, struct.unpack_from('<Q', d, SLOT + 0x88)[0])
        if kind in (5, 6): uc.reg_write(UC_ARM64_REG_X2, index)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.emu_start(FN[kind], END, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        res = uc.reg_read(UC_ARM64_REG_X0) & 1 if kind not in (3, 5) else 0
        fo.write(struct.pack('<IfIiIIII', kind, margin, area, index, res, st['efound'], st['evalue'], st['area'] if hasarea else 0))
        fo.write(d + bytes(uc.mem_read(D, SIZE)) + struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<3I', *e) for e in st['log']))
cover = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:80]), file=sys.stderr)
