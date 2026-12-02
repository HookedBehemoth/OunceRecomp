# Runs the unloading of a scene (f_80a34330, with the deleting of nodes f_80a34820, the check f_80a34620 and the node
# table's code) and the sorting of the nodes' resources (f_83a6abf0 with f_83a6ab10) under unicorn and writes the cases
# for host_libs.cpp. Stubs that log: the locks, the residency's release f_80a3a420, f_80a34640, f_8019d5e0, the release of
# a texture f_83ac8310, the sleep (it sets the states of resources), operator delete, the stages' virtual call.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_unload/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 kind, u32 log count, per entry u32 id, u64 x 4 arguments, u32 write count,
# per write u32 offset, u32 value; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0xc000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, NODES, RES, RLIST, DESCS, DPTR, VIEWS, VIEW, STAGES, HQ, TABLE, LIST, SYS = (D, D + 0x3500, D + 0x4000, D + 0x4c00, D + 0x5000, D + 0x5800,
    D + 0x5900, D + 0x5c00, D + 0x7000, D + 0x7240, D + 0x7300, D + 0x7400, D + 0x7500)
MAN = D + 0x8440 - 0x7aa0                                            # (only its scene table, at D + 0x8440, is read)
FNR = ((0x80a34330, 0x80a3461c), (0x80a34620, 0x80a34640), (0x80a34820, 0x80a34aa8), (0x83a6abf0, 0x83a6ac68), (0x83a6ab10, 0x83a6abec),
       (0x80a33690, 0x80a33714), (0x8034b0c0, 0x8034b23c), (0x8034b240, 0x8034b260), (0x83ab6960, 0x83ab6968))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
x = lambda i: uc.reg_read(X[i])
w = lambda i: x(i) & 0xffffffff
st, hits = {}, set()
def stub(uc, a, s, k):
    args, writes, rng = [x(0), 0, 0, 0], [], st['rng']
    if k == 3: args[1] = x(1)                                       # the residency's release
    elif k == 4: args[1], args[2] = w(1), w(2) & 1                   # the levels
    elif k == 5: args[1], args[2] = w(1) & 1, w(2) & 1               # the refresh
    elif k == 6: args = [x(1), x(2), uc.mem_read(x(3), 1)[0], w(4) & 1]
    elif k == 7:                                                    # the sleep
        args[0] = 0
        st['sleeps'] += 1
        for r in range(st['res']):
            if struct.unpack('<I', uc.mem_read(RES + 0x20 * r + 0x18, 4))[0] >> 30 == 0 and (rng.random() < 0.4 or st['sleeps'] > 6): writes.append((RES + 0x20 * r + 0x18 - D, 0))
    for o, v in writes: uc.mem_write(D + o, struct.pack('<I', v))
    st['log'].append((k, args, writes))
    if k == 11: uc.reg_write(X[0], 10000)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 12: 0x83c61e90, 13: 0x83c61ea0, 3: 0x80a3a420, 4: 0x80a34640, 5: 0x8019d5e0, 6: 0x83ac8310, 7: 0x809667e0,
             8: 0x8021dea0, 9: STUB + 0x10, 11: 0x80e5a5c0}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def memset(uc, a, s, u):
    uc.mem_write(x(0), bytes([x(1) & 255]) * x(2)); uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, memset, begin=0x83c62360, end=0x83c62360)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        ndesc = rng.choice((0, 1, 3, 6))
        kinds, slots = rng.sample(range(40), 6), list(range(6))
        for j in range(ndesc): put('BB', DESCS + 0x40 * j, kinds[j], slots[j]), put('Q', DPTR + 8 * j, DESCS + 0x40 * j)
        put('iiQ', SCENE + 0x80, ndesc, 0, DPTR)
        # the tree
        nodes = rng.choice((0, 1, 4, 9, 14))
        kind = rng.choice((0, 0, 0, 1)) if nodes else 0
        st['res'] = 0
        put('BB', SCENE + 0x1e20, 7, rng.choice((0, 0, 1, 2)) if kind == 0 else 0)
        for j in range(nodes):
            a = NODES + 0x80 * j
            have = [d for d in range(ndesc) if rng.random() < 0.5]
            order = list(have)
            if kind == 1 or m[SCENE + 0x1e21 - D]: rng.shuffle(order)
            mask = sum(1 << d for d in have)
            lst = RLIST + 0x40 * j
            put('BBHIIIQ', a, 0, 0, j, rng.getrandbits(32), 0, mask, lst if have or rng.random() < 0.5 else 0)
            for k, d in enumerate(order):
                r = RES + 0x20 * st['res']; st['res'] += 1
                put('QQBxxxIIhh', r, 0, 0, kinds[d], rng.getrandbits(32), rng.choice((0, 0, 0, 5, 0x40000000, 0x80000001, 0xc0000000)), 0, 0)
                put('Q', lst + 8 * k, r if kind == 1 or rng.random() < 0.95 else 0)
            if j:
                while True:
                    p, c = rng.randrange(j), rng.randrange(4)
                    if not q_(m, NODES + 0x80 * p + 0x20 + 8 * c): break
                put('Q', NODES + 0x80 * p + 0x20 + 8 * c, a), put('Q', a + 0x18, NODES + 0x80 * p)
        put('IHBB', SCENE, rng.getrandbits(32), rng.getrandbits(16), 0, rng.randrange(16))
        put('QQ', SCENE + 8, NODES if nodes else 0, rng.getrandbits(64))
        put('iiQ', SCENE + 0x50, rng.choice((0, 5, 14)), 0, TABLE), put('iiQ', SCENE + 0x60, rng.randrange(4), rng.choice((0, 1, 20)), LIST)
        for j in range(16): put('Q', TABLE + 8 * j, NODES + 0x80 * j)
        put('H', SCENE + 0x1e48, rng.choice((0, 0, 1)))
        put('B', SCENE + 0x2db1, rng.randrange(9))
        # the views
        views = rng.randrange(4)
        put('iiQ', SCENE + 0x1e28, views, 0, VIEWS)
        for v in range(views):
            put('Q', VIEWS + 0xf8 * v + 8, VIEW + 0x600 * v), put('I', VIEWS + 0xf8 * v + 0xc0, rng.randrange(4))
            a = VIEW + 0x600 * v
            put('H', a + 0x5a0, rng.getrandbits(16)), put('Q', a + 0xe0, rng.getrandbits(32))
            put('iiQ', a + 0xf0, rng.randrange(3), 0, STAGES + 0x20 * v), put('Q', a + 0x120, rng.choice((0, HQ + 0x40 * v)))
            for k in range(2): put('Q', STAGES + 0x20 * v + 8 * k, STAGES + 0x80 + 0x10 * (2 * v + k)), put('Q', STAGES + 0x80 + 0x10 * (2 * v + k), STAGES + 0x180)
            put('I', HQ + 0x40 * v + 0x10, 5)
        put('Q', STAGES + 0x180 + 0x48, STUB + 0x10)
        put('Q', SYS + 0x80, MAN), put('I', SYS + 0xaa8, rng.choice((0, 4, 4, 4)))
        put('Q', MAN + 0x7aa0 + 8 * (m[SCENE + 4 - D] & 15), rng.choice((0, SCENE, SCENE)))
        put('Q', D + 0xbff8, rng.choice((0, 1, 1, 1)))
        uc.mem_write(D, bytes(m))
        out.write(bytes(m))
        uc.mem_write(0x84eb0cf8, struct.pack('<Q', SYS if m[0xbff8] else 0))
        st['log'], st['sleeps'] = [], 0
        uc.reg_write(X[0], SCENE if kind == 0 else NODES), uc.reg_write(X[1], SCENE + 0x80)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start((0x80a34330, 0x83a6abf0)[kind], END, count=3000000)
        except UcError as e: print('case', i, 'kind', kind, e, 'pc %x lr %x' % (uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        st['log'] = [e for e in st['log'] if e[0] != 11]
        out.write(struct.pack('<II', kind, len(st['log'])))
        for k, args, writes in st['log']:
            out.write(struct.pack('<I4QI', k, *args, len(writes)))
            for o, v in writes: out.write(struct.pack('<II', o, v))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
def q_(m, a): return struct.unpack_from('<Q', m, a - D)[0]
main()
