# Runs the engine's material_option_bool 0x80512b40 and material_option_string 0x80516980 under unicorn on random
# materials (own choices as switches and texts, with and without an index table, shading models with default choices,
# random Patricia trees) and number texts, and writes the cases with the engine's results for host_libs.cpp.
# libc_memcmp and tolower are done in Python.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/material_options/emu.py <cases.bin> [n] [seed]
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

SPANS = [(0x80512b40, 0x80512f90), (0x80516980, 0x80516be4)]
MEMCMP = 0x83c61f00
def h_memcmp():
    a, b = rd(arg(0), arg(2)), rd(arg(1), arg(2))
    return 0 if a == b else (1 if a > b else 0xffffffff)
TOLOWER = [struct.unpack_from('<I', img, a - B)[0] for a in (0x80512d40, 0x80512d78)]
def target(a):
    i = struct.unpack_from('<I', img, a - B)[0]
    o = i & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
bl = next(a for a in range(0x80512d30, 0x80512d50, 4) if struct.unpack_from('<I', img, a - B)[0] >> 26 == 0x25)
HOOKS.update({MEMCMP: h_memcmp, target(bl): lambda: ord(chr(arg(0) & 0xff).lower())})
ready(SPANS)
MAT, INFOS, DATA, SHINFO, NAME, BITS, TEXTS, IDX, MODELS, STR, DICS = [OBJ + 0x2000 * i for i in range(11)]
KEYS = [b'o_water_volume', b'o_water_volume_surface', b'o_far_material', b'gsys_geometry_culling', b'o_a', b'o_water_type']
NUMBERS = [b'0', b'1', b'2', b'-1', b'+3', b'', b'x', b'true', b'00', b'07', b'08', b'010', b'0x', b'0x0', b'0x1F', b'0xfg', b'0b', b'0b2', b'0b101', b'-0x10',
           b'+0b1', b'2147483647', b'2147483648', b'-2147483648', b'-2147483649', b'4294967296', b'0xffffffff', b'0x100000000', b'037777777777',
           b'040000000000', b'12abc', b'1 ', b' 1', b'-', b'+', b'--1', b'0X1', b'9', b'99999999999', b'214748364', b'2147483650', b'0xFFFFFFFF0', b'0b0', b'000']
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
def text(rng, at):
    t = rng.choice(NUMBERS) if rng.random() < 0.8 else bytes(rng.choice(b'0123456789abfx+-') for _ in range(rng.randrange(0, 13)))
    w(at, 'H%ds' % (len(t) + 1), len(t), t)
    return struct.pack('<B', len(t)) + t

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
        key = pick(KEYS)
        w(NAME, 'QI', NAME + 0x20, len(key)); w(NAME + 0x20, '%ds' % (len(key) + 1), key)
        own = pick([0, 1, 2, 3, 3, 3, 3])          # none, no info, no dictionary, all
        w(MAT + 0x18, 'Q', INFOS); w(INFOS + 0x10, 'Q', DATA if own else 0); w(DATA, 'Q', SHINFO if own >= 2 else 0); w(SHINFO + 0x40, 'Q', DICS if own == 3 else 0)
        d, nk = pick_dic(rng, DICS)
        bits_, switches, first, table = rng.getrandbits(32), rng.randrange(0, 5), rng.randrange(0, 3), rng.random() < 0.6
        w(DATA + 0x28, 'QQQ', BITS, TEXTS, IDX if table else 0); w(DATA + 0x46, 'HH', switches, first); w(BITS, 'I', bits_)
        idx = [pick([0xffff, 0, 1, 2, 3, 4, 5, 6, 7]) for _ in range(12)]
        w(IDX, '12H', *idx)
        out.write(struct.pack('<B', len(key)) + key + struct.pack('<BIHHB12H', own, bits_, switches, first, table, *idx) + d)
        for i in range(8):
            out.write(text(rng, STR + 0x40 * i)); w(TEXTS + 8 * i, 'Q', STR + 0x40 * i)
        nm = rng.randrange(0, 3)
        w(MAT + 0x20, 'I', nm); w(MAT + 0x28, 'Q', MODELS)
        out.write(struct.pack('<B', nm))
        for m in range(nm):
            P, F, O = MODELS + 0x100 + 0x20 * m, MODELS + 0x200 + 0x40 * m, MODELS + 0x400 + 0x200 * m
            has = rng.random() < 0.9
            d, nk = pick_dic(rng, DICS + 0x800 * (1 + m))
            w(MODELS + 8 * m, 'Q', P); w(P + 8, 'Q', F); w(F + 8, 'QQ', O, DICS + 0x800 * (1 + m) if has else 0)
            out.write(struct.pack('<B', has) + d)
            for k in range(len(KEYS)):
                chosen, df = rng.random() < 0.9, rng.randrange(0, 3)
                # (a choices dictionary: only its keys are read)
                C = DICS + 0x3000 + 0x200 * (m * len(KEYS) + k)
                w(O + 0x28 * k + 8, 'Q', C if chosen else 0); w(O + 0x28 * k + 0x1a, 'H', df)
                out.write(struct.pack('<BH', chosen, df))
                for c in range(3):
                    out.write(text(rng, C + 0x80 + 0x40 * c)); w(C + 8 + 0x10 * (c + 1), 'iHHQ', 0, 0, 0, C + 0x80 + 0x40 * c)
        r = run(0x80512b40, MAT, NAME)
        a = run(0x80516980, MAT, NAME)
        s = b''
        if a:
            while rd(a + len(s), 1) != b'\0': s += rd(a + len(s), 1)
        out.write(struct.pack('<IBB', r & 0xffffffff, a != 0, len(s)) + s)
    out.close()
    coverage(SPANS)

main()
