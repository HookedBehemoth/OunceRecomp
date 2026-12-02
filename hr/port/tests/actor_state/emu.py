# The functions the actor judges call, under unicorn on random objects. Kinds: 0 the area test 0x8036dc10, 1
# gamedata_get_bool 0x8022d9c0, 2 f_83b04fc0 (the state reset, with f_83b04f20 and slot_presence_notify), 3
# slot_presence_notify 0x80711ce0, 4 f_80713fd0 (both with f_80714120). Logging stubs: the mutex calls, the map objects'
# show and hide, the map's range call, the groups' call, the listener, the flag array's count (its word +8).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/actor_state/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, argument, maps present, groups present, result, out byte; u64 hash; the region before,
# after; u32 log length, entries of 3 u64 (id, a, b).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x4000, 0x20000000, 0x30000000
FN = [0x8036dc10, 0x8022d9c0, 0x83b04fc0, 0x80711ce0, 0x80713fd0]
SPANS = [(0x8036dc10, 0x8036dff4), (0x8022d9c0, 0x8022db2c), (0x83b04f20, 0x83b05040), (0x80711ce0, 0x80711e50), (0x80713fd0, 0x80714118),
         (0x80714120, 0x80714258)]
AREA, POS, SLOT, GD, BT, AT, BOOLS, ARRS, BITS, VT, LIST, MAPS, PLAC, HASHES, ENTS, LISTENER, OUT = (
    0x0, 0x100, 0x200, 0x400, 0x500, 0x580, 0x600, 0x700, 0x900, 0xa00, 0xb00, 0xe00, 0x1000, 0x2800, 0x2900, 0x3e00, 0x3f00)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in SPANS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
LOCK, UNLOCK, SHOW, HIDE, RANGE, GROUP, LISTEN, COUNT = (0x83c62460, 0x83c62470, 0x80f2bf70, 0x810042d0, 0x8024f7c0, 0x80542ac0, END + 0x100, END + 0x200)
MAPP, GROUPP = struct.unpack_from('<Q', img, 0x84c9df00 - B)[0], 0x84eaedb0
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def on_stub(uc, a, sz, ud):
    if a == COUNT: uc.reg_write(UC_ARM64_REG_X0, struct.unpack('<I', uc.mem_read(x(0) + 8, 4))[0])
    elif a == GROUP: st['log'].append((6, struct.unpack('<Q', uc.mem_read(x(1), 8))[0], x(2) & 1))
    elif a == RANGE: st['log'].append((5, x(0), (x(1) & 0xffff) << 32 | x(2) & 0xffffffff))
    else: st['log'].append(({LOCK: 1, UNLOCK: 2, SHOW: 3, HIDE: 4, LISTEN: 7}[a], x(0), x(1) & 1 if a == LISTEN else 0))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (LOCK, UNLOCK, SHOW, HIDE, RANGE, GROUP, LISTEN, COUNT): uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
hits = set()
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

PLACEMENTS = [v & (1 << 64) - 1 for v in (
    -0x72bcd8a720eaec8f, -0x5973248ffff75e4b, -0x266b4c79e9a75946, -0x22208c82d5a084f1, 0x2523101c04ea2c9e, 0x30350cbaeaaff8d9,
    0x3c860e18b23caf0f, 0x3d6c327ae80d028b, 0x7070f9cc211774c9, -0x7f69947f8c15771d, -0x75456ed88a30110f, -0x67a071632422800a,
    -0x27b7ea94567add47, 0x764febda00a99935)]

def make(rng, hash_):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def h(o, v): struct.pack_into('<H', d, o, v & 0xffff)
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    def p(o, v, null=0.0): q(o, 0 if rng.random() < null else D + v)
    pos = [rng.uniform(-10, 10) for _ in range(3)]
    f(POS, *pos); d[AREA + 0xa0] = rng.getrandbits(1)
    for k in range(2):
        s = AREA + 0x20 + 0x40 * k
        for r in range(3):
            row = [rng.uniform(-.2, .2) for _ in range(3)]
            f(s + 16 * r, *row, -sum(a * b for a, b in zip(row, pos)) + rng.uniform(-.9, 1.3) * rng.choice((1, .5)))
        bit = rng.choice((0, 1, 2, 3, 11, 12, 13, 31))
        if bit in (11, 12, 13): f(s, pos[1] + rng.uniform(-1, 1), pos[2] + rng.uniform(-1, 1))
        w(s + 0x30, 1 << bit | (rng.getrandbits(32) if rng.random() < .15 else 0) | (1 << 21 if rng.random() < .25 else 0) | (1 << 22 if rng.random() < .25 else 0))
    # the flags
    name = struct.unpack_from('<I', d, OUT + 0x80)[0] | 1
    for o, table, cap in ((GD + 0x20, BT, rng.choice((0, 1, 4, 7))), (GD + 0x80, AT, rng.choice((0, 1, 4, 7)))):
        slots = {}
        for nm in rng.sample([name, 0x111, 0x222, 0x333, rng.getrandbits(32) | 1], rng.randint(0, 5)):
            if len(slots) < cap:
                i = nm % cap
                while i in slots: i = (i + 1) % cap
                slots[i] = nm
        for i in range(8): w(table + 8 * i, slots.get(i, 0)); w(table + 8 * i + 4, rng.choice((i, i, 9)))
        p(o, table, .1); w(o + 0xc, cap)
    w(GD + 0x10, rng.choice((8, 3))); p(GD + 0x18, BOOLS); w(GD + 0x70, rng.choice((8, 3))); p(GD + 0x78, ARRS)
    for i in range(8):
        d[BOOLS + 0x18 * i + 0x16] = rng.getrandbits(1)
        p(ARRS + 0x40 * i, VT); w(ARRS + 0x40 * i + 8, rng.choice((0, -1, 1, 5))); p(ARRS + 0x40 * i + 0x28, BITS + i)
    q(VT + 0x20, COUNT)
    # the placement
    p(SLOT + 0x60, 0x3000, .5)
    if rng.random() < .25: q(SLOT + 0x60, rng.getrandbits(40) | 1)
    p(SLOT + 0x80, LISTENER, .3); p(LISTENER, VT + 0x40); q(VT + 0x40 + 0x38, LISTEN)
    q(SLOT + 0x88, hash_)
    w(SLOT + 0x98, sum(1 << b for b in range(32) if rng.random() < (.06 if b in (0, 10, 23) else .2)))
    w(SLOT + 0xa8, rng.choice((5, 6))); h(SLOT + 0xae, rng.choice((0xffff, 3, 0xfffe, 0)))
    # the maps
    n = rng.choice((0, 1, 2)); off = 0x18
    nodes = [LIST + 0x250] + [MAPS + 0x80 * k + off for k in range(n)]
    for i, o in enumerate(nodes): p(o, nodes[i - 1]); p(o + 8, nodes[(i + 1) % len(nodes)])
    w(LIST + 0x260, n); w(LIST + 0x264, off)
    p(MAPP_OBJ + 0xc0, LIST, 0)
    for k in range(2):
        m, pl = MAPS + 0x80 * k, PLAC + 0x800 * k
        w(m + 8, rng.choice((5, 6))); p(m + 0x10, pl)
        hs = sorted({rng.getrandbits(64) for _ in range(6)} | ({hash_} if rng.random() < .7 else set()))
        cnt = rng.choice((len(hs), len(hs), 1, 0, -1))
        for i, v in enumerate(hs): q(HASHES + 0x80 * k + 8 * i, v)
        p(pl + 0x710, HASHES + 0x80 * k, .08); w(pl + 0x718, cnt)
        for t in range(64):
            w(pl + 0x110 + 0x18 * t, rng.choice((0, 0, 0, 1, 2))); p(pl + 0x118 + 0x18 * t, ENTS + 0x48 * rng.randrange(8))
    for e in range(10):
        q(ENTS + 0x48 * e, hash_ if rng.random() < .5 else rng.getrandbits(64)); p(ENTS + 0x48 * e + 8, 0x3000 + 8 * e, .2)
    return bytes(d), name

MAPP_OBJ = 0x3c00
out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 6000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind = c % 5
        hash_ = rng.choice((rng.getrandbits(64), rng.choice(PLACEMENTS), rng.choice(PLACEMENTS)))
        if rng.random() < .05: hash_ = (hash_ + rng.choice((1, -1))) % 2**64
        d, name = make(rng, hash_)
        maps, groups = rng.choice((0, 1, 2, 2, 2, 2)), int(rng.random() < .8)
        arg = rng.choice((name, name, 0x111, 0x222, 0x333, 0)) if kind == 1 else rng.choice((0, 1, 2)) if kind == 2 else 0
        st['log'] = []
        uc.mem_write(D, d)
        if maps == 1: uc.mem_write(D + MAPP_OBJ + 0xc0, bytes(8))
        d = bytes(uc.mem_read(D, SIZE))
        uc.mem_write(MAPP, struct.pack('<Q', D + MAPP_OBJ if maps else 0)); uc.mem_write(GROUPP, struct.pack('<Q', D if groups else 0))
        uc.mem_write(STK + 0x100, struct.pack('<I', arg)); uc.mem_write(STK + 0x200, b'\xee')
        args = {0: (D + AREA, D + POS, hash_), 1: (D + GD, STK + 0x200, arg), 2: (D + SLOT, STK + 0x100), 3: (D + SLOT,), 4: (D + SLOT,)}[kind]
        for i, a in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, a)
        for r, v in ((UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, STK + 0x8800), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        uc.emu_start(FN[kind], END, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        res = uc.reg_read(UC_ARM64_REG_X0) & 0xff if kind < 3 else 0
        fo.write(struct.pack('<6IQ', kind, arg, maps == 2, groups, res, uc.mem_read(STK + 0x200, 1)[0], hash_) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<3Q', *e) for e in st['log']))
cover = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
