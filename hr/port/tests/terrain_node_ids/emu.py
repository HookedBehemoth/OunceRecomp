# Runs the node id builders under unicorn and writes the cases for host.cpp:
#   kind 0: f_80a33720 whole (x0 the scene) with f_80a33a00, f_80a33960, f_80a33690, f_8034b0c0 and f_8034b240 run;
#           f_80a34640 (returns a random word), f_8019d5e0 and f_80a33ad0 are logging stubs; now and then a stub also
#           writes what f_80a33720 reads after it (the view array +0x78, a view's +0x10, the view count +0x1e28), and
#           the writes are logged for the host's stubs to repeat.
#   kind 1: f_8034b0c0 whole (x0 the list {count, capacity, entries}, x1 a slot holding f_8034b240) on random lists.
# Inputs: random quadtrees (depth 0..7, null children, random high nibbles and stale levels / ids / paths), now and
# then a chain 17..20 deep (the level wraps mod 16) or the scene root below the top; node counts equal, smaller,
# larger, 0 or negative; capacities around the count (0, 1 or -1 where the list would hold a null); the id table
# prefilled with node pointers; serials with shared low 30 bits and random top bits; the view array null or with
# null / zero / nonzero +0x10 entries, view counts 0..4; the level-ends prefilled at random; lists of -3..70 entries.
# pacibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_node_ids/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 segment count, per segment u32 offset, u32 length, the bytes before, the
# engine's bytes after; u32 log count, per entry u32 id (1 f_80a34640, 2 f_8019d5e0, 3 f_80a33ad0), u64 x0, u32 w1,
# u32 w2, u64 the result, u32 write count, per write u64 address, u32 length, the bytes.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, RSIZE = 0x10000000, 0x20000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, NODES, TABLE, LISTH, LIST, VIEWS, VOBJ, CMPSLOT = (D, D + 0x4000, D + 0xc000, D + 0xd000, D + 0xe000,
                                                         D + 0xf000, D + 0xf100, D + 0xf200)
FNS = [(0x80a33720, 0x80a33958), (0x80a33a00, 0x80a33ad0), (0x80a33960, 0x80a339fc), (0x80a33690, 0x80a33714),
       (0x8034b0c0, 0x8034b23c), (0x8034b240, 0x8034b260)]
REQ, REFRESH, VIEWFN = 0x80a34640, 0x8019d5e0, 0x80a33ad0

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, RSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)

RANGE = set()
for lo, hi in FNS:
    RANGE.update(range(lo, hi, 4))
hits = set()
state = {}

def code(uc, addr, size, ud):
    hits.add(addr)

for lo, hi in FNS:
    uc.hook_add(UC_HOOK_CODE, code, begin=lo, end=hi - 4)

def stub(uc, addr, size, ud):
    rng = state['rng']
    k = {REQ: 1, REFRESH: 2, VIEWFN: 3}[addr]
    r = rng.getrandbits(64) if k == 1 else 0
    # side effects on what f_80a33720 reads after its hooks: the view array pointer (+0x78), the views' +0x10 words
    # and the view count (+0x1e28, read once before the refresh loop)
    writes = []
    if rng.random() < 0.3:
        for _ in range(rng.randrange(1, 4)):
            w = rng.randrange(3 if k != 3 else 1)
            if k == 3 or w == 0:
                writes.append((SCENE + 0x1e28, struct.pack('<I', rng.choice((0, 1, 2, 5)))))
            elif w == 1:
                writes.append((SCENE + 0x78, struct.pack('<Q', rng.choice((0, VIEWS)))))
            else:
                writes.append((VOBJ + 0x20 * rng.randrange(3) + 0x10, struct.pack('<Q', rng.choice((0, 1, 1 << 40)))))
    for a, b in writes:
        uc.mem_write(a, b)
    state['log'].append((k, uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff,
                         uc.reg_read(UC_ARM64_REG_X2) & 0xffffffff, r, writes))
    if k == 1:
        uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

for a in (REQ, REFRESH, VIEWFN):
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)

def run(pc, regs):
    for r, v in regs:
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

def serial(rng, pool):
    v = rng.choice(pool) if pool and rng.random() < 0.3 else rng.getrandbits(30)
    pool.append(v)
    return v | (rng.getrandbits(2) << 30)

def tree(rng, mem):
    depth = rng.randrange(0, 8)
    pnull = rng.choice((0.0, 0.3, 0.5, 0.7))
    nodes = []
    def grow(parent, d):
        i = len(nodes)
        nodes.append([parent, [None] * 4])
        if d < depth and len(nodes) < 350:
            for c in range(4):
                if rng.random() >= pnull and len(nodes) < 350:
                    nodes[i][1][c] = grow(i, d + 1)
        return i
    grow(None, 0)
    chain = rng.random() < 0.08
    if chain:                                      # a chain past 16 levels under a random node
        at = rng.randrange(len(nodes))
        for _ in range(rng.randrange(17, 21)):
            slot = rng.randrange(4)
            if nodes[at][1][slot] is not None:
                at = nodes[at][1][slot]
                continue
            j = len(nodes)
            nodes.append([at, [None] * 4])
            nodes[at][1][slot] = j
            at = j
    pool = []
    for i, (parent, ch) in enumerate(nodes):
        a = NODES - D + i * 0x40
        mem[a:a + 0x40] = bytes(rng.getrandbits(8) for _ in range(0x40))
        struct.pack_into('<BBHII', mem, a, rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(16),
                         serial(rng, pool), rng.getrandbits(32))
        struct.pack_into('<Q', mem, a + 0x18, 0 if parent is None else NODES + parent * 0x40)
        for c in range(4):
            struct.pack_into('<Q', mem, a + 0x20 + 8 * c, 0 if ch[c] is None else NODES + ch[c] * 0x40)
    return nodes, chain

def scene_case(rng):
    mem = bytearray(RSIZE)
    nodes, chain = tree(rng, mem)
    n = len(nodes)
    s = SCENE - D
    mem[s:s + 0x2e00] = bytes(rng.getrandbits(8) for _ in range(0x2e00))
    wild = chain
    root = NODES
    if rng.random() < 0.1 and n > 1:
        root = NODES + rng.randrange(1, n) * 0x40
        wild = True
    if rng.random() < 0.04:
        root = 0
    count = rng.choice((n, n, n, max(n - rng.randrange(1, 5), 1), n + rng.randrange(1, 5), 0, -1, 1))
    if chain and count == -1: count = 0          # stale ids past the table
    if count > n: wild = True
    cap = rng.choice((n, n + 3, max(n - 3, 0), 0, 1, -1, rng.randrange(0, n + 1)))
    if wild: cap = rng.choice((0, 1, -1))
    struct.pack_into('<Q', mem, s + 8, root)
    struct.pack_into('<iiQiiQ', mem, s + 0x50, count, rng.getrandbits(31), TABLE, rng.getrandbits(31), cap, LIST)
    # the table prefilled with node pointers (stale)
    for k in range(0x1000 // 8):
        struct.pack_into('<Q', mem, TABLE - D + 8 * k, NODES + rng.randrange(n) * 0x40)
    for k in range(0x1000 // 8):
        struct.pack_into('<Q', mem, LIST - D + 8 * k, rng.getrandbits(64))
    # the views
    if rng.random() < 0.15:
        struct.pack_into('<Q', mem, s + 0x78, 0)
    else:
        struct.pack_into('<Q', mem, s + 0x78, VIEWS)
        for j in range(3):
            r = rng.random()
            struct.pack_into('<Q', mem, VIEWS - D + 8 * j, 0 if r < 0.3 else VOBJ + 0x20 * j)
            struct.pack_into('<Q', mem, VOBJ - D + 0x20 * j + 0x10,
                             0 if rng.random() < 0.6 else rng.choice((1, 1 << 63, rng.getrandbits(64))))
    struct.pack_into('<I', mem, s + 0x1e28, rng.choice((0, 1, 2, 3, 4)))
    segs = [(s, 0x2e00), (NODES - D, len(nodes) * 0x40), (TABLE - D, 0x1000), (LIST - D, 0x1000),
            (VIEWS - D, 0x200)]
    return mem, segs

def sort_case(rng):
    mem = bytearray(RSIZE)
    nn = rng.choice((0, 1, 2, 3, 4, 5, rng.randrange(6, 71), rng.randrange(6, 71), -1, -3))
    pool = []
    m = max(nn, 1) + 2
    for i in range(m):
        a = NODES - D + i * 0x40
        struct.pack_into('<I', mem, a + 4, serial(rng, pool) if rng.random() < 0.9 or not pool else rng.choice(pool) | (rng.getrandbits(2) << 30))
    struct.pack_into('<iiQ', mem, LISTH - D, nn, rng.getrandbits(31), LIST)
    for k in range(max(nn, 0)):
        struct.pack_into('<Q', mem, LIST - D + 8 * k, NODES + rng.randrange(m) * 0x40)
    struct.pack_into('<Q', mem, CMPSLOT - D, 0x8034b240)
    segs = [(NODES - D, m * 0x40), (LISTH - D, 0x10), (LIST - D, max(nn, 0) * 8 + 8), (CMPSLOT - D, 8)]
    return mem, segs

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    state['rng'] = rng
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = 0 if k % 3 else 1
        mem, segs = scene_case(rng) if kind == 0 else sort_case(rng)
        uc.mem_write(D, bytes(mem))
        state['log'] = []
        if kind == 0:
            run(0x80a33720, [(UC_ARM64_REG_X0, SCENE)])
        else:
            run(0x8034b0c0, [(UC_ARM64_REG_X0, LISTH), (UC_ARM64_REG_X1, CMPSLOT)])
        after = bytes(uc.mem_read(D, RSIZE))
        # the engine writes only inside the segments
        pos = 0
        for o, l in sorted(segs) + [(RSIZE, 0)]:
            if o > pos:
                assert after[pos:o] == bytes(mem[pos:o]), hex(pos)
            pos = max(pos, o + l)
        out.write(struct.pack('<II', kind, len(segs)))
        for o, l in segs:
            out.write(struct.pack('<II', o, l))
            out.write(bytes(mem[o:o + l]))
            out.write(after[o:o + l])
        out.write(struct.pack('<I', len(state['log'])))
        for e in state['log']:
            out.write(struct.pack('<IQIIQI', *e[:5], len(e[5])))
            for a, b in e[5]:
                out.write(struct.pack('<QI', a, len(b)) + b)
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
