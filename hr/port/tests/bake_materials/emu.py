# Runs the engine's bake_entry_material_check 0x80431090 under unicorn; the virtual calls are logged with their results.
# The option names' dictionaries are built here, as a Patricia tree over the keys' bits.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_materials/emu.py <cases.bin> [n] [seed]
import sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80431090, 0x8043139c),))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84ca3058), b'\x01')
cstr = lambda a: bytes(emu.uc.mem_read(a, 64)).split(b'\0')[0]
emu.on(0x83c61ee0, lambda: len(cstr(emu.x(0))))
emu.on(0x83c61f00, lambda: int(bytes(emu.uc.mem_read(emu.x(0), emu.x(2))) != bytes(emu.uc.mem_read(emu.x(1), emu.x(2)))))
st = {}
def ret(tag, args):
    def f():
        v = st[tag]; v = v() if callable(v) else v
        emu.log(tag, emu.x(0), *(emu.x(1 + i) & 0xffffffff for i in range(args)), v); return v
    return emu.stub(f)
S = {t: ret(t, n) for t, n in ((1, 0), (2, 1), (3, 1), (4, 0), (5, 0), (6, 0), (7, 1))}
def find():
    ok, index = st[8]()
    emu.log(8, emu.x(0), emu.x(2), emu.u64(emu.x(3)), ok, index & 0xffffffff)
    emu.put(emu.x(1) + 0x18, 'i', index); return ok
S[8] = emu.stub(find)

NAMES = [b'bake', b'uking_bake', b'Lightmap', b'a', b'shadow_bake0', b'gsys_bake1', b'ba', b'xbake']
def bit(k, i): return k[len(k) - 1 - (i >> 3)] >> (i & 7) & 1 if (i >> 3) < len(k) else 0
def dic(keys):
    """entries of [refBit, left, right, key]: the root, then the keys"""
    e = [[-1, 0, 0, b'']]
    def descend(k, limit):
        p, c, side = 0, e[0][1], 0
        while e[p][0] < e[c][0] < limit: p, side, c = c, bit(k, e[c][0]), e[c][1 + bit(k, e[c][0])]
        return p, side, c
    for k in keys:
        o = e[descend(k, 1 << 30)[2]][3]; b = 0
        while bit(k, b) == bit(o, b): b += 1
        p, side, c = descend(k, b)
        n = len(e); e.append([b] + ([c, n] if bit(k, b) else [n, c]) + [k]); e[p][1 + side] = n
    d = emu.alloc(8 + 16 * len(e))
    for i, (r, l, h, k) in enumerate(e):
        emu.put(d + 8 + 16 * i, 'iHHQ', r, l, h, emu.new(struct.pack('<H', len(k)) + k + b'\0'))
    emu.put(d, 'Ii', 0, len(keys)); return d

def case(rng, out):
    emu.begin(rng)
    n = rng.choice([0, 1, 2, 3, 5])
    obj = emu.new(q(emu.vtable(v0=S[1], vc8=S[6], vd8=S[7])))
    el = emu.new(q(emu.vtable(v0=S[4], v38=S[5], v50=S[3], v60=S[8])))
    data = emu.new(q(emu.vtable(v28=S[2])))
    want = rng.choice(NAMES)
    mats, index = emu.alloc(0x80 * 6), []
    for i in range(6):
        r = emu.rnd(0xa8); struct.pack_into('<Q', r, 0x38, dic(rng.sample(NAMES, rng.randrange(len(NAMES)))) if rng.random() < 0.9 else 0)
        index.append(rng.choice([0, 1, 2])); struct.pack_into('<H', r, 0xa0, index[i])
        emu.put(mats + 0x80 * i, 'Q', emu.new(r))
    order = list(range(6)); listed = rng.random() < 0.5
    if listed: rng.shuffle(order)
    model = emu.rnd(0x118); count = rng.choice([n, n, 2]); struct.pack_into('<H', model, 0xf6, count)
    struct.pack_into('<QQ', model, 0x108, mats, emu.new(q(*(mats + 0x80 * i for i in order))) if listed else 0)
    model = emu.new(model)
    entry = emu.rnd(0x28); struct.pack_into('<i', entry, 0x24, rng.choice([count, count, count, -1, count + 1])); entry = emu.new(entry)
    rows = emu.new(emu.rnd(0x68 * 12)); size = len(want) + 1
    for i in range(12):
        emu.put(rows + 0x68 * i, 'Qi', emu.new(want + b'\0zz') if rng.random() < 0.97 else emu.new(b'\0\0'), rng.choice([size, size, size, size - 1]))
        emu.put(rows + 0x68 * i + 0x60, 'I', rng.choice([1, 1, 1, 5, 0]))
    emu.put(imgq(0x84cd9270), 'Q', emu.new(struct.pack('<iIQ', rng.choice([12, 12, 12, 4]), 0, rows)))
    emu.put(DATA + 0x10, 'Q', emu.u64(imgq(0x84cd9270)))
    names = [emu.new(b'Shape%d\0' % i) for i in range(6)]; seen = [0]
    def name(): seen[0] = order[emu.x(1)]; return names[emu.x(1)]
    strict = rng.random() < 0.3
    def material():
        if rng.random() < 0.2: return 0, rng.randrange(5)
        return 1, rng.choice([-1, index[seen[0]], index[seen[0]], 2 if strict else index[seen[0]]])
    z = lambda v: v if rng.random() < 0.96 else 0
    st.update({1: z(model), 2: z(el), 3: z(entry), 4: rng.choice([1, 2, 3, 4, 5, 5, 0, 6]), 5: rng.choice([0, 0, 1, 1, 2]), 6: n, 7: name, 8: material})
    emu.run(out, 0, 0x80431090, [data, z(obj), emu.new(struct.pack('<I', rng.getrandbits(32)))])
main(case, emu.report, 4000)
