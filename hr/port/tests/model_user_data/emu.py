# Runs two spans of the engine's model_instance_setup under unicorn and writes the cases with the engine's results for
# host_libs.cpp:
#   - the user data step 0x80513a64..0x8051404c (the cast, the skin counts, eight look-ups in the model file's user data
#     dictionary): random dictionaries (Patricia trees built here and checked key by key), the eight names present or
#     absent, near misses of them, random values and counts, no dictionary;
#   - the material state step 0x80514cf0..0x80514dbc on random material sets.
# The ModelUnit cast and the counts are stubs; libc_memcmp is done in Python. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/model_user_data/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
size = max(len(img), 0x05000000)
uc.mem_map(B, (size + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
S_CAST, S_SHAPES, S_MATS = STUB, STUB + 0x10, STUB + 0x20
MEMCMP = 0x83c61f00
NAMES = [(0x84ca9ed8, b'has_only_cube_map_lod'), (0x84ca9f08, b'disable_deviation'), (0x84ca9ee8, b'lod_max_deviation'),
         (0x84ca9ef8, b'lod_cube_map_level'), (0x84ca9f18, b'lod_force_skinning_low_scale'),
         (0x84ca9f28, b'lod_ignore_low_resolutions_for_handheld'), (0x84ca9f38, b'lod_force_level_ride'),
         (0x84ca9f48, b'lod_ignore_fovy_scale_timeline')]
# The name objects {text, length} (the engine's static inits fill them): placed here, their pointers in the image
NOBJ = STK + 0xc000
for i, (slot, text) in enumerate(NAMES):
    struct.pack_into('<Q', img, slot - B, NOBJ + 0x10 * i)
uc.mem_write(B, bytes(img))
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
for i, (slot, text) in enumerate(NAMES):
    uc.mem_write(NOBJ + 0x10 * i, struct.pack('<QQ', NOBJ + 0x100 + 0x40 * i, len(text)))
    uc.mem_write(NOBJ + 0x100 + 0x40 * i, text)
SP = STK + 0x8000
st = {}
reached = set()
SPANS = [(0x80513a64, 0x8051404c), (0x80514cf0, 0x80514dbc)]

def hook(uc, a, sz, ud):
    r = None
    if a == S_CAST: r = uc.reg_read(UC_ARM64_REG_X0)
    elif a == S_SHAPES: r = st['shapes']
    elif a == S_MATS: r = st['mats'] & 0xffffffff
    elif a == MEMCMP:
        x, y, n = (uc.reg_read(r_) for r_ in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
        p, q = bytes(uc.mem_read(x, n)), bytes(uc.mem_read(y, n))
        r = 0 if p == q else (1 if p > q else 0xffffffff)
    if r is not None:
        uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x100)
uc.hook_add(UC_HOOK_CODE, hook, begin=MEMCMP, end=MEMCMP)
def cover(uc, a, sz, ud): reached.add(a)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 1)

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

def start(pc, stop, regs):
    for r, v in regs.items(): uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X29, SP + 0x200)
    uc.ctl_flush_tb()
    uc.emu_start(pc, stop, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

U, VT, Q, MF, MI, RES, DIC = OBJ, OBJ + 0x400, OBJ + 0x800, OBJ + 0xa00, OBJ + 0xc00, OBJ + 0x1000, OBJ + 0x1100
UD, KEYS, VALS, ENT, FSHP, SR, FVTX = (OBJ + 0x2000, OBJ + 0x3000, OBJ + 0x4000, OBJ + 0x6000, OBJ + 0x7000, OBJ + 0x8000,
                                       OBJ + 0x9000)
SET, MATS, MPTR, MOBJ, SHAD = OBJ + 0xa000, OBJ + 0xa100, OBJ + 0xb000, OBJ + 0xc000, OBJ + 0x10000
MAXS, MAXM, MAXV = 6, 6, 20

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    uc.mem_write(VT, bytes(0x300))
    for off, fn in ((0, S_CAST), (0x1e8, S_SHAPES), (0xc8, S_MATS)): uc.mem_write(VT + off, struct.pack('<Q', fn))
    for _ in range(n):
        # ---- the user data step
        shapes = rng.randrange(0, MAXS + 1)
        st['shapes'] = shapes
        skins = [rng.choice([0, 0, 1, 1, 2, 3, 4, 5, 8, rng.getrandbits(8)]) for _ in range(MAXS)]
        lod = rng.choice([0, 1, 2, 3, 4, 5, rng.getrandbits(8)])
        q = bytearray(rng.getrandbits(8) for _ in range(0x98))
        q[0x87] = rng.choice([0, 0, 1, 2, 3, 3, rng.getrandbits(8)])
        has_dic = rng.random() < 0.9
        nodes = None
        while nodes is None:
            keys = [t for _, t in NAMES if rng.random() < 0.5]
            for _, t in NAMES:
                if rng.random() < 0.15:
                    b = bytearray(t); k = rng.randrange(len(b)); b[k] ^= 1 << rng.randrange(7)
                    if b[k] == 0: b[k] = 0x41
                    keys.append(bytes(b))
                if rng.random() < 0.1: keys.append(t[rng.randrange(1, 4):])
            keys += [bytes(rng.randrange(0x61, 0x7b) for _ in range(rng.randrange(1, 12))) for _ in range(rng.randrange(0, 4))]
            keys = list(dict.fromkeys(keys)); rng.shuffle(keys)
            nodes = build(keys)
        datas = []
        for k in keys:
            vals = [rng.choice([0, 0, 1, rng.getrandbits(32)]) for _ in range(MAXV)]
            datas.append((vals, rng.choice([0, -1, 1, 3, 15, 16, MAXV])))
        uc.mem_write(U, bytes(0x400))
        uc.mem_write(U, struct.pack('<Q', VT)); uc.mem_write(U + 0x17, bytes([lod]))
        uc.mem_write(U + 0xd8, struct.pack('<Q', MF)); uc.mem_write(MF + 0x60, struct.pack('<Q', MI))
        uc.mem_write(MI + 0x10, struct.pack('<Q', RES))
        uc.mem_write(RES + 0x50, struct.pack('<QQ', UD, DIC if has_dic else 0))
        uc.mem_write(U + 0x100, struct.pack('<Q', ENT))
        for k in range(MAXS):
            uc.mem_write(ENT + 0x70 * k, struct.pack('<Q', FSHP + 0x80 * k))
            uc.mem_write(FSHP + 0x80 * k + 0x48, struct.pack('<Q', SR + 0x40 * k))
            uc.mem_write(SR + 0x40 * k + 8, struct.pack('<Q', FSHP + 0x80 * k))
            uc.mem_write(FSHP + 0x80 * k + 0x10, struct.pack('<Q', FVTX + 0x80 * k))
            uc.mem_write(FVTX + 0x80 * k + 0x54, bytes([skins[k]]))
        uc.mem_write(DIC, struct.pack('<II', 0, len(keys)))
        for i, nd in enumerate(nodes):
            uc.mem_write(DIC + 8 + 0x10 * i, struct.pack('<iHHQ', nd.bit, nd.child[0].index, nd.child[1].index, KEYS + 0x40 * i))
            uc.mem_write(KEYS + 0x40 * i, struct.pack('<H', len(nd.key)) + nd.key)
        for i, (vals, c) in enumerate(datas):
            uc.mem_write(UD + 0x40 * i, struct.pack('<QQi', 0, VALS + 0x80 * i, c))
            uc.mem_write(VALS + 0x80 * i, struct.pack('<%dI' % MAXV, *vals))
        uc.mem_write(Q, bytes(q))
        start(0x80513a64, 0x8051404c, {UC_ARM64_REG_X19: U, UC_ARM64_REG_X24: Q + 0x48, UC_ARM64_REG_X28: Q})
        out.write(struct.pack('<iBBI', shapes, lod, has_dic, len(nodes)) + bytes(skins) + bytes(q))
        for nd in nodes: out.write(struct.pack('<iHHH', nd.bit, nd.child[0].index, nd.child[1].index, len(nd.key)) + nd.key)
        for vals, c in datas: out.write(struct.pack('<i%dI' % MAXV, c, *vals))
        out.write(bytes(uc.mem_read(Q, 0x98)))

        # ---- the material state step
        mc = rng.randrange(-1, MAXM + 1); st['mats'] = mc
        info = rng.getrandbits(32); ptrs = rng.random() < 0.3; sflags = rng.getrandbits(8)
        mats = [(rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32)) for _ in range(MAXM)]
        uc.mem_write(U + 0x38, struct.pack('<Q', SET))
        uc.mem_write(U + 0x108, struct.pack('<QQ', MOBJ, MPTR if ptrs else 0))
        for m in range(MAXM):
            at = MOBJ + 0x80 * (MAXM - 1 - m if ptrs else m)
            uc.mem_write(at, struct.pack('<Q', SHAD + 0x100 * m))
            uc.mem_write(MPTR + 8 * m, struct.pack('<Q', at))
            uc.mem_write(SHAD + 0x100 * m + 0x88, struct.pack('<Q', SHAD + 0x1000 + 0x300 * m))
            uc.mem_write(SHAD + 0x1000 + 0x300 * m + 0x208, struct.pack('<I', mats[m][2]))
            uc.mem_write(MATS + 0x14 * m, struct.pack('<IIIII', mats[m][0], mats[m][1], 0, 0, 0))
        uc.mem_write(SET, bytes(0x40)); uc.mem_write(SET + 8, struct.pack('<Q', MATS)); uc.mem_write(SET + 0x21, bytes([sflags]))
        start(0x80514cf0, 0x80514dbc, {UC_ARM64_REG_X19: U, UC_ARM64_REG_X21: info})
        out.write(struct.pack('<iIBB', mc, info, ptrs, sflags))
        for m in mats: out.write(struct.pack('<III', *m))
        for m in range(MAXM): out.write(uc.mem_read(MATS + 0x14 * m, 8))
        out.write(uc.mem_read(SET + 0x21, 1))
    out.close()
    total = [x for lo, hi in SPANS for x in range(lo, hi, 4)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
