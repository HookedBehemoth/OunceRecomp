# Runs the engine's draw_binding_entries_init 0x80521a70 (with f_80521e20, the occlusion query's f_83607df0 and the
# storage block location f_801805a0) under unicorn on random shape items, with and without their entries, and writes the
# cases with the engine's results for host_libs.cpp. The allocator and ubo_object_block_alloc are stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shape_bindings/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
STOP = STUB + 0x800
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(29)]
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
pw = lambda a, v: struct.pack_into('<Q', img, a - B, v)
arg = lambda i: uc.reg_read(X[i])
s0 = lambda: uc.reg_read(UC_ARM64_REG_S0)
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
bits = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
calls = []
reached = set()
HOOKS = {}
def hook(uc, a, sz, ud):
    r = HOOKS[a]()
    if r is not None: uc.reg_write(X[0], r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def ready(spans):
    uc.mem_write(B, bytes(img)); uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
    for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    for lo, hi in spans: uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: reached.add(a), begin=lo, end=hi - 1)
def coverage(spans):
    total = [x for lo, hi in spans for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)
class Node:
    def __init__(s, key, bit, parent):
        s.key, s.bit, s.parent, s.child, s.index = key, bit, parent or s, [s, s], 0
def num(key): return int.from_bytes(key, 'big')
def bitof(key, b): return (num(key) >> (b & 0xffffffff)) & 1 if b >= 0 else 0
def mismatch(a, b):
    x = num(a) ^ num(b)
    return (x & -x).bit_length() - 1
def build(keys):
    root = Node(b'', -1, None)
    nodes = [root]
    def search(key):
        if root.child[0] is root: return root
        node = root.child[0]
        while True:
            prev, node = node, node.child[bitof(key, node.bit)]
            if node.bit <= prev.bit: return prev
    for key in keys:
        cur = search(key)
        bit = mismatch(cur.key, key)
        while bit < cur.parent.bit: cur = cur.parent
        if bit < cur.bit:
            new = Node(key, bit, cur.parent)
            new.child[bitof(key, bit) ^ 1] = cur
            cur.parent.child[bitof(key, cur.parent.bit)] = new
            cur.parent = new
        elif bit > cur.bit:
            new = Node(key, bit, cur)
            new.child[bitof(key, bit) ^ 1] = cur if bitof(cur.key, bit) == bitof(key, bit) ^ 1 else root
            cur.child[bitof(key, cur.bit)] = new
        else:
            v = num(key)
            bit = (v & -v).bit_length() - 1
            if cur.child[bitof(key, bit)] is not root: bit = mismatch(cur.child[bitof(key, bit)].key, key)
            new = Node(key, bit, cur)
            new.child[bitof(key, bit) ^ 1] = cur.child[bitof(key, bit)]
            cur.child[bitof(key, bit)] = new
        new.index = len(nodes)
        nodes.append(new)
    for key in keys:   # (every key is found)
        prev, node = root, root.child[0]
        while prev.bit < node.bit: prev, node = node, node.child[bitof(key, node.bit)]
        if node.key != key: return None
    return nodes


SPANS = [(0x80521a70, 0x80521e1c), (0x80521e20, 0x80521fdc), (0x83607df0, 0x83607e80), (0x801805a0, 0x80180794)]
S = 23
MEMCMP, STRLEN = 0x83c61f00, 0x83c61ee0
U, IT, RES, PROG, MODEL, ROWS, COLS, DICS, STATE, SET, CACHE, MOBJ, SHAD, MRES, QUERY, ENTS, SHP, ALLOC, CTX, MEM = [OBJ + 0x1000 * i for i in range(20)]
st = {}
def h_memcmp():
    a, b = rd(arg(0), arg(2)), rd(arg(1), arg(2))
    return 0 if a == b else (1 if a > b else 0xffffffff)
def h_strlen():
    n = 0
    while rd(arg(0) + n, 1) != b'\0': n += 1
    return n
def h_alloc():
    st['size'], st['align'] = arg(1), arg(2)
    return MEM
def h_block():
    d = arg(1)
    st['block'] = struct.unpack('<I', rd(d, 4)) + struct.unpack('<QIIQQQ', rd(d + 8, 40)) + (arg(2),)
    return 1
K_ALLOC = STUB
HOOKS.update({MEMCMP: h_memcmp, STRLEN: h_strlen, K_ALLOC: h_alloc, 0x80522050: h_block})
ready(SPANS)
w(q(0x84c9dff0), 'Q', OBJ + 0x3f000)
w(ALLOC, 'Q', ALLOC + 0x100); w(ALLOC + 0x130, 'Q', K_ALLOC); w(CTX + 8, 'QQ', ALLOC, 0x77770000)
KEYS = [b'gsys_geometry_culling_index_stream8', b'gsys_geometry_culling_index_stream16', b'gsys_geometry_culling_index_stream32', b'gsys_a', b'bb', b'index_stream8']
def dic(rng, at, keys):
    """a dictionary of the keys at `at`; its bytes for the host"""
    nodes = build(keys)
    if nodes is None: return None
    w(at, 'Ii', 0, len(keys))
    out = struct.pack('<i', len(keys))
    for i, nd in enumerate(nodes):
        w(at + 8 + 0x10 * i, 'iHHQ', nd.bit, nd.child[0].index, nd.child[1].index, at + 0x200 + 0x40 * i)
        w(at + 0x200 + 0x40 * i, 'H%ds' % (len(nd.key) + 1), len(nd.key), nd.key)
        out += struct.pack('<iHHB', nd.bit, nd.child[0].index, nd.child[1].index, len(nd.key)) + nd.key
    return out
def pick_dic(rng, at):
    while True:
        keys = [k for k in KEYS if rng.random() < 0.6]
        rng.shuffle(keys)
        d = dic(rng, at, keys)
        if d is not None: return d, len(keys)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        st.update(size=0, align=0, block=(0,) * 8)
        rand = lambda a, k: uc.mem_write(a, bytes(rng.getrandbits(8) for _ in range(k)))
        caches, data, blocksize = rng.randrange(0, 4), pick([0, 8, 100, 0xffff]), pick([0, 0, 0x1234])
        ptrs, views, shape, mat = rng.random() < 0.3, rng.randrange(0, 4), rng.randrange(0, 3), rng.randrange(0, 3)
        setp = pick([0, 1, 1])
        flags59, path, kind, b58 = pick([0, 0, 1, 1, 2, 3]) | rng.getrandbits(8) & 0xfc, rng.getrandbits(32), rng.getrandbits(16), rng.getrandbits(8)
        hasq, fmt = rng.random() < 0.6, rng.randrange(-1, 4)
        # the programs
        D = b''
        for p in range(2):
            P, MO = PROG + 0x40 * p, MODEL + 0x100 * p
            count, stride, has = pick([0, 3, 7, 8, 9]), rng.randrange(1, 9), rng.random() < 0.9
            while True:
                keys = [k for k in KEYS if rng.random() < 0.5]
                rng.shuffle(keys)
                d = dic(rng, DICS + 0x800 * p, keys)
                if d is not None: break
            cols = [pick([0xff, rng.randrange(0, stride)]) for _ in range(8)]
            rows = [pick([0xffffffff, rng.randrange(0, 16), rng.getrandbits(32)]) for _ in range(64)]
            w(P + 0x18, 'Q', ROWS + 0x200 * p); w(P + 0x28, 'Q', MO); w(MO + 0x78, 'Q', DICS + 0x800 * p if has else 0)
            w(MO + 0xb8, 'Q', COLS + 0x20 * p); w(MO + 0xc0, 'B', count); w(MO + 0xff, 'B', stride)
            w(COLS + 0x20 * p, '8B', *cols); w(ROWS + 0x200 * p, '64I', *rows)
            D += struct.pack('<BBB8B64I', has, count, stride, *cols, *rows) + d
        # the resource
        rand(RES, 0x6a0)
        slots, ents, owners, nent = [], [], [], 0
        for i in range(S):
            prog, own = pick([-1, 0, 0, 1]), i if rng.random() < 0.7 else rng.randrange(0, S)
            obj, state = rng.getrandbits(32), pick([-1, 0, 1])
            if own == i and prog < 0: own = (i + 1) % S
            e = -1
            if own == i: e = nent; nent += 1
            elif rng.random() < 0.3 and nent: e = rng.randrange(0, nent)
            a = RES + 0x40 * i
            w(a + 0x18, 'QQQ', 0 if prog < 0 else PROG + 0x40 * prog, obj, 0 if state < 0 else STATE + 0x80 * state); w(a + 0x3d, 'B', own)
            slots.append((prog, own, obj, state)); ents.append(e)
        w(RES + 0x5d0, '%db' % S, *ents)
        count6 = pick([nent, nent, nent, nent + 1, 0 if not nent else nent])
        unk6c = rng.getrandbits(32)
        w(RES + 0x66c, 'II', unk6c, blocksize); w(RES + 0x674, 'HBB', data, count6, caches)
        sf = [rng.getrandbits(8) for _ in range(2)]
        for i in range(2): w(STATE + 0x80 * i + 0x58, 'B', sf[i])
        # the unit and the item
        w(U + 0x38, 'Q', SET if setp else 0); w(SET, 'Q', CACHE); w(SET + 0x20, 'B', views)
        c0 = bytes(rng.getrandbits(8) for _ in range(3))
        for v in range(3): w(CACHE + 0x78 * v + 0x74, 'B', c0[v])
        w(U + 0x100, 'Q', SHP); w(SHP + 0x70 * shape, 'Q', SHP + 0x800); w(SHP + 0x848, 'Q', RES)
        mo = MOBJ + 0x80 * (2 - mat if ptrs else mat)
        w(U + 0x108, 'QQ', MOBJ, MOBJ + 0x800 if ptrs else 0); w(MOBJ + 0x800 + 8 * mat, 'Q', mo); w(mo, 'Q', SHAD); w(SHAD + 0x88, 'Q', MRES)
        m8, ma, mb, mc = rng.getrandbits(8), rng.getrandbits(8), rng.randrange(0, 6), pick([rng.randrange(0, 64), rng.getrandbits(8)])
        w(MRES + 0x158, 'BBBBB', m8, 0, ma, mb, mc)
        rand(IT, 0x88); rand(MEM, 0x1000)
        stride = 0x10 + 0x10 * caches
        old_ents = bytes(rng.getrandbits(8) for _ in range(0x800))
        ecount = nent
        uc.mem_write(ENTS, old_ents)
        for i in range(ecount):
            if rng.random() < 0.3: w(ENTS + stride * i, 'Q', 0)
        old_ents = rd(ENTS, 0x800)
        w(IT + 8, 'Q', U); w(IT + 0x18, 'HH', shape, mat); w(IT + 0x22, 'H', kind); w(IT + 0x54, 'IBB', path, b58, flags59)
        w(IT + 0x5e, 'BBQ', ecount, stride, ENTS); w(IT + 0x80, 'Q', QUERY if hasq else 0)
        w(IT + 0x3b, '%db' % S, *ents)
        w(QUERY + 0x28, 'iI', fmt, 0x5555)
        out.write(struct.pack('<BHIB?BBBIIHBBi', caches, data, blocksize, views, ptrs, shape, mat, setp, unk6c, path, kind, b58, flags59, fmt if hasq else -100) + D)
        for (prog, own, obj, state), e in zip(slots, ents): out.write(struct.pack('<bBIbb', prog, own, obj, state, e))
        out.write(struct.pack('<BB2B3B', count6, ecount, *sf, *c0) + struct.pack('<5B', m8, ma, mb, mc, 0) + old_ents + rd(MEM + 0x40, 0x800))
        run(0x80521a70, IT, CTX)
        res = q(IT + 0x60)
        def prog_of(a): return 0xff if a == 0 else (a - PROG) // 0x40
        out.write(rd(IT + 0x10, 4) + rd(IT + 0x22, 2) + rd(IT + 0x2c, 15 + 23) + rd(IT + 0x54, 6) + rd(IT + 0x5e, 2))
        out.write(struct.pack('<BBB', 0 if res == 0 else 1 if res == ENTS else 2 if res == MEM + 0x40 else 3, q(IT + 0x68) == RES, q(IT + 0x70) == MRES))
        out.write(bytes(rd(CACHE + 0x78 * v + 0x74, 1)[0] for v in range(3)) + rd(QUERY + 0x28, 8))
        out.write(struct.pack('<II', st['size'], st['align']) + struct.pack('<IQIIQQQI', *st['block']) + rd(MEM + 0x38, 3))
        body = bytearray(rd(res, 0x800)) if res else bytearray(0x800)
        out.write(bytes(body))
    out.close()
    coverage(SPANS)

main()
