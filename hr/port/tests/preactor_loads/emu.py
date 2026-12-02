# The pre-actors' collect rule and load queues under unicorn on random placements. Kinds: 0 the judge's load test
# 0x8036c130, 1 its load distance 0x8036bdb0, 2 actor_preactor_render_update 0x83b0aa38..0x83b0af38 (the collect loop; the
# judge's two functions run), 3 0x83b0af38..0x83b0b1e8 (the loads sorted and queued), 4 0x83b0b50c..0x83b0b59c (the finishes).
# actor_display_radius_scale, actor_point_distance_test, f_8036e740, f_8036bfe0 and the queue's push f_83b0cb20 run from
# the image. Logging stubs: the expression of a condition, the presence notes, the state reset, the mutex and lock calls,
# the observer's calls, the load-finished test (the info's word +0x30), the wake-up of the queue's waiters.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_loads/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, slot count, observer, result, every-load-by-reference, the region before, after; u32 log
# length, entries of 3 u32 (id, address, word).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x5000, 0x20000000, 0x30000000
SPANS = [(0x8036c130, 0x8036c3e8), (0x8036bdb0, 0x8036bfc8), (0x83b0aa38, 0x83b0b1e8), (0x83b0b50c, 0x83b0b59c), (0x83b0cb20, 0x83b0cc3c)]
EXTRA = [(0x8036d850, 0x8036d9a8), (0x8036d9b0, 0x8036db40), (0x8036e740, 0x8036e940), (0x8036bfe0, 0x8036c130), (0x8036c550, 0x8036c5b0),
         (0x83b0c22c, 0x83b0c24c)]
(J, R, SLOTS, INFOS, ROWS, RINFOS, MGR, LARR, NAMES, SLOTP, SETP, LOADS, DIST, QUEUE, CELLS, OBS, VT, INFOP) = (
    0x0, 0x100, 0x800, 0x1000, 0x1800, 0x2000, 0x3c00, 0x2800, 0x2a00, 0x2b00, 0x2c00, 0x2d00, 0x2e00, 0x2f00, 0x3000, 0x3200, 0x3800, 0x3a00)
NS, NI = 8, 5      # placements (0x100 each), types
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in SPANS + EXTRA:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
SHOWN, HIDDEN, RESET, EXPR = 0x80711ce0, 0x80713fd0, 0x83b04fc0, 0x800b2720
LOCK, UNLOCK, RLOCK, RUNLOCK = 0x83c62460, 0x83c62470, 0x83c61f40, 0x83c61f50
ADD, UPDATE, FINISHED, NOTIFY, WAIT = 0x83bf3ad0, 0x83bf4030, 0x80715430, 0x83c61e50, 0x8012f790
COUNTFN = END + 0x100      # the points' count, vfunc +0x40
GD, MGRP, JP, OBSP = (struct.unpack_from('<Q', img, a - B)[0] for a in (0x84c9e180, 0x84c9e238, 0x84c9f3e0, 0x84c9f3e0))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
for p, v in ((MGRP, MGR), (0x84eb1940, MGR), (GD, 0x3900)): uc.mem_write(p, struct.pack('<Q', D + v))
st = {}
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
IDS = {SHOWN: 1, HIDDEN: 2, LOCK: 4, UNLOCK: 5, ADD: 7, UPDATE: 8, RLOCK: 9, RUNLOCK: 10}
def on_stub(uc, a, sz, ud):
    r = None
    if a == RESET: st['log'].append((3, x(0) & 0xffffffff, struct.unpack('<I', uc.mem_read(x(1), 4))[0]))
    elif a == EXPR:
        st['log'].append((6, x(2) & 0xffffffff, 0))
        uc.mem_write(x(1), bytes([x(2) >> 1 & 1]))
        r = x(2) & 1
    elif a == FINISHED: r = struct.unpack('<I', uc.mem_read(x(0) + 0x30, 4))[0] & 1
    elif a == COUNTFN: r = 7
    elif a == ADD: st['log'].append((7, x(1) & 0xffffffff, 0))
    elif a in IDS: st['log'].append((IDS[a], x(0) & 0xffffffff, 0))
    elif a == WAIT: raise RuntimeError('wait')
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (SHOWN, HIDDEN, RESET, LOCK, UNLOCK, EXPR, ADD, UPDATE, FINISHED, RLOCK, RUNLOCK, NOTIFY, WAIT, COUNTFN):
    uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
hits = set()
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def h(o, v): struct.pack_into('<H', d, o, v & 0xffff)
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    def p(o, v, null=0.0): q(o, 0 if rng.random() < null else D + v)
    def bits(n, chance, rest=0.1): return sum(1 << b for b in range(n) if rng.random() < chance.get(b, rest))
    p(J, VT); p(J + 8, VT + 0x100)
    q(VT + 0x38, 0x8036c130); q(VT + 0x40, 0x8036bdb0); q(VT + 0x98, 0x8036bfd0)
    q(VT + 0x138, 0x8036c550); q(VT + 0x140, COUNTFN)
    for k in range(14):
        if rng.random() < .5: w(J + 0x10 + 12 * k, 0x7fc00000)
        else: f(J + 0x10 + 12 * k, *(rng.uniform(-80, 80) for _ in range(3)))
    # the types
    for k in range(NI):
        i, r, ri = INFOS + 0x100 * k, ROWS + 0x100 * k, RINFOS + 0x100 * k
        w(i + 0x10, rng.choice((k, k, k, k + 100)))
        w(i + 0xbc, bits(32, {0: .3, 17: .4, 23: .3, 24: .15, 25: .25}))
        p(i + 0xc8, ROWS + 0x100 * k, .15)
        w(r + 0x80, rng.choice((0, 1, 2, 4, 5, 6, 7, 8, rng.getrandbits(32))))
        f(r + 0xb4, rng.choice((-1.0, rng.uniform(0, 40), rng.uniform(0, 40), rng.uniform(0, 90)))); w(r + 0xb8, rng.randint(0, 13))
        p(ri, INFOS + 0x100 * k)
        w(ri + 0x30, rng.getrandbits(1))
        w(ri + 0x38, rng.choice((0, 1, 7, 7, 7, 0x80000000, 0xffffffff)))
        w(ri + 0x3c, bits(32, {8: .85, 9: .2, 10: .3, 11: .3, 14: .3, 16: .5}))
    if rng.random() < .1: q(RINFOS + 0x100 * rng.randrange(NI), 0); st['nulltype'] = 1
    # the placements
    for k in range(NS):
        s, t = SLOTS + 0x100 * k, rng.randrange(NI)
        w(s + 0xc, rng.choice((0, rng.getrandbits(32) | 8)))
        if rng.random() < .4: w(s + 0x10, 0x7fc00000)
        else: f(s + 0x10, rng.uniform(-20, 20))
        w(s + 0x14, bits(32, {0: 1, 1: .5, 2: .3}))
        f(s + 0x18, *(rng.uniform(-80, 80) for _ in range(3)))
        f(s + 0x48, *(rng.uniform(.1, 3) for _ in range(3)))
        p(s + 0x58, INFOS + 0x100 * t); p(s + 0x68, RINFOS + 0x100 * t, .1)
        w(s + 0x98, rng.choice((0x3800, 0x3000, 0x3800, 0x800)) | bits(32, {}, .04) if rng.random() < .8 else rng.getrandbits(32))
        h(s + 0x9c, rng.getrandbits(16) & (0xffff if rng.random() < .3 else 0xfffe))
        w(s + 0xf0, rng.choice((0x7fffffff, 0, 1, 2, 5))); w(s + 0xf4, rng.choice((0x7fffffff, 0, 1, 2, 3)))
        p(SLOTP + 8 * k, s)
    for k, name in enumerate((b'Reference\0', b'Refer\0', b'ReferencX\0', b'StackInfo\0')): d[NAMES + 16 * k:NAMES + 16 * k + len(name)] = name
    p(MGR + 0x260, MGR + 0x10); w(MGR + 0x10 + 0x20, rng.choice((8, 8, 4))); p(MGR + 0x10 + 0x28, LARR)
    d[MGR + 0x268] = rng.getrandbits(8) & (0xff if rng.random() < .3 else 0xfe)
    for k in range(8):
        l = LARR + 0x20 * k
        w(l, k + 1 if k < 7 and rng.random() < .7 else 0x7fffffff)
        w(l + 4, rng.getrandbits(1) << 31 | (k + 1 if k < 7 and rng.random() < .7 else 0x7fffffff))
        p(l + 8, SLOTS + 0x100 * rng.choice((0, 0, rng.randrange(NS))), .1); p(l + 0x10, SLOTS + 0x100 * rng.randrange(NS), .1)
        name = rng.choice((0, 0, 0, 0, 1, 2, 3))
        q(l + 0x18, rng.choice((0x83cdbf46, D + NAMES)) if name == 0 else D + NAMES + 16 * name)
    # the renderer
    w(R + 0x568, rng.choice((0, 1, NI, NI))); p(R + 0x570, INFOP)
    for k, t in enumerate(rng.sample(range(NI), NI)): p(INFOP + 8 * k, RINFOS + 0x100 * t)
    n = rng.randint(0, NI)
    w(R + 0x578, n); w(R + 0x57c, rng.choice((NI, NI, 1, 2))); p(R + 0x580, LOADS)
    for k, t in enumerate(rng.sample(range(NI), NI)): p(LOADS + 8 * k, RINFOS + 0x100 * t)
    w(R + 0x588, rng.choice((NI, NI, 3, 1))); p(R + 0x590, DIST)
    for k in range(8): f(DIST + 4 * k, rng.choice((rng.uniform(-1, 90), float(rng.randint(0, 2)), -3.4028234663852886e38, 3.4028234663852886e38)))
    w(R + 0x5c8, 3); w(R + 0x5cc, rng.choice((NS, NS, NS, 2, 4))); p(R + 0x5d0, SETP)
    p(R + 0x5f8, QUEUE); w(R + 0x600, rng.getrandbits(32) & (0xffffffff if rng.random() < .2 else ~4))
    for o, cells in ((QUEUE + 0x30, CELLS), (QUEUE + 0x58, CELLS + 0x100)):
        cap = rng.choice((1, 2, 4, 8))
        head = rng.randint(0, 20); used = rng.choice((0, cap, rng.randint(0, cap)))
        w(o, cap); p(o + 8, cells); q(o + 0x10, head); q(o + 0x18, head + used)
        for i in range(head, head + cap): q(cells + 16 * (i & cap - 1) + 8, i + 1 if i < head + used else i)
    w(OBS + 0x160, rng.choice((5, 5, 4, 3))); w(OBS + 0x164, 4)
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 6000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
KINDS = [0, 1, 2, 2, 2, 2, 3, 4]
RUN = {0: (0x8036c130, END), 1: (0x8036bdb0, END), 2: (0x83b0aa38, 0x83b0af38), 3: (0x83b0af38, 0x83b0b1e8), 4: (0x83b0b50c, 0x83b0b59c)}
# (the engine's parts follow each other: the cached code of one would run past the end of another)
for a in (0x83b0af38, 0x83b0b1e8, 0x83b0b59c):
    uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: uc.emu_stop() if a == RUN[st['kind']][1] else None, begin=a, end=a)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind = KINDS[c % len(KINDS)]
        d = make(rng)
        count, obs = rng.choice((0, 1, NS, NS, NS)), int(rng.random() < .8)
        st['log'], st['kind'] = [], kind
        uc.mem_write(D, d)
        uc.mem_write(0x84eb8490, struct.pack('<Q', D + OBS if obs else 0))
        uc.mem_write(STK + 0x100, struct.pack('<IIQ', count, 0, D + SLOTP))
        for r, v in ((UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, STK + 0x8800), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        if kind < 2:
            uc.reg_write(UC_ARM64_REG_X0, D + J); uc.reg_write(UC_ARM64_REG_X1, D + SLOTS)
        else:
            for r, v in ((UC_ARM64_REG_X28, D + R), (UC_ARM64_REG_X21, STK + 0x100), (UC_ARM64_REG_X20, D + J)): uc.reg_write(r, v)
        uc.emu_start(*RUN[kind], count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RUN[kind][1], hex(uc.reg_read(UC_ARM64_REG_PC))
        res = uc.reg_read(UC_ARM64_REG_X0) & 1 if kind == 0 else uc.reg_read(UC_ARM64_REG_S0) if kind == 1 else 0
        fo.write(struct.pack('<5I', kind, count, obs, res, d[MGR + 0x268] & 1) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<3I', *e) for e in st['log']))
cover = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:80]), file=sys.stderr)
