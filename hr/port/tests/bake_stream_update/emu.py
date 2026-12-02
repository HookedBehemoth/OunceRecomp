# Runs the engine's bake_scene_stream_update 0x8083fba0 under unicorn, with the parameters' getters, the config's poll
# 0x80841ac0, the resource helpers, mode 1's f_832976b0 and the sort 0x80842640 from the image.
# Stubbed: the casts (the result is [object+8]), the focus, the file request, the release filter, hash and seed, the new
# stage's set-up, the dropping of the files, the probes' functions, the mutex, the formatting (done here) (all logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_stream_update/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8083fba0, 0x80841770), (0x80841ac0, 0x80841c50), (0x8083f820, 0x8083f8e8), (0x832976b0, 0x83297730)),
          code=((0x8083f8f0, 0x8083fba0), (0x80841770, 0x80841840), (0x80842640, 0x80843ab0), (0x80843ab0, 0x80843b10),
                (0x8051e9d0, 0x8051eb10), (0x83297e00, 0x83298000), (0x83297800, 0x832978c0), (0x82d02fb0, 0x82d03060),
                (0x82d02a20, 0x82d02ad0), (0x82d01c30, 0x82d01cd8), (0x80a783a0, 0x80a78420)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84c9e840, 0x84ca5830, 0x84ca5820, 0x84ca5810, 0x84c9e858): emu.uc.mem_write(imgq(g), b'\x01')
G_STAGE, G_QUEUE, G_FOCUS, G_PROBES = (imgq(a) for a in (0x84c9e8a0, 0x84ca0448, 0x84c9f3e0, 0x84ca0fa8))
T_REQUEST, T_FILTER, T_SEED, T_HASH, T_LOCK, T_UNLOCK, T_FOCUS, T_DROP, T_SETUP, T_LEVEL, T_INIT, T_ALLOC, T_UPDATE, T_LOAD = range(1, 15)
def text(a):
    b = bytes(emu.uc.mem_read(a, 0x100)).split(b'\0')[0]
    return struct.unpack('<9Q', (b + bytes(72))[:72])
def logged(tag, n, result=None):
    def f():
        r = result() if result else 0
        emu.log(tag, *(emu.x(i) for i in range(n)), r); return r
    return f
bit = lambda: emu.rng.choice([0, 1, 1])
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
S_FILTER = emu.stub(logged(T_FILTER, 2, bit)); S_SEED = emu.stub(logged(T_SEED, 1, lambda: emu.rng.getrandbits(40)))
emu.on(0x80689bf0, logged(T_HASH, 2, lambda: emu.rng.choice([0, emu.rng.getrandbits(64)])))
emu.on(0x83c62460, logged(T_LOCK, 1)); emu.on(0x83c62470, logged(T_UNLOCK, 1))
emu.on(0x80b59d10, logged(T_DROP, 1, bit)); emu.on(0x80845540, logged(T_SETUP, 1)); emu.on(0x80841840, logged(T_LEVEL, 2))
emu.on(0x801ac960, lambda: (emu.log(T_LOAD, emu.x(0) - 0x80), None)[1])
def request():
    r = bit(); emu.log(T_REQUEST, emu.x(0), *text(emu.u64(emu.x(1))), r); return r
emu.on(0x80841fb0, request)
def fmt():
    buf, size = emu.u64(emu.x(0)), emu.u32(emu.x(0) + 8)
    b = bytes(emu.uc.mem_read(emu.x(1), 0x100)).split(b'\0')[0].decode()
    s = (b % (bytes(emu.uc.mem_read(emu.x(2), 16)).split(b'\0')[0].decode(), emu.x(3) & 0xffffffff, emu.x(4) & 0xffffffff)).encode()
    emu.uc.mem_write(buf, s[:size - 1] + b'\0'); return min(len(s), size - 1)
emu.on(0x80062b70, fmt)
def focus():
    p = emu.position; emu.uc.reg_write(XREG[1], p[2]); emu.log(T_FOCUS, *p); return p[0] | p[1] << 32
S_FOCUS = emu.stub(focus); S_OBJECT = emu.stub(lambda: emu.x(0))
def allocate():
    emu.log(T_ALLOC, emu.x(1), emu.x(0), emu.x(2), emu.spare); return emu.spare
emu.on(0x8005ebe0, allocate)
def init(): emu.log(T_INIT, emu.x(0), emu.u64(emu.x(1)), emu.x(2))
emu.on(0x80844480, init)
emu.on(imgq(imgq(0x84ca5860) + 0x20), logged(T_UPDATE, 1)); S_UPDATE = emu.stub(logged(T_UPDATE, 1))

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0])); struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def chain(n, make, own):
    made = []
    for _ in range(n):
        b = make(); header(b, made)
        for o in own: b[o] = (b[o] & 0xfe) | emu.rng.choice([0, 1, 1])
        made.append(emu.new(b))
    return made[-1]
def entry(named):
    def make():
        b = emu.rnd(0x50)
        load = emu.rng.choice([0.0, 0.0, 0.0, -1.0, 100.0, 300.0, 2000.0])
        if named: struct.pack_into('<Qfii', b, 0x38, emu.new(emu.rng.choice([b'A', b'Bc', b'Def', b'Ghij', b'']) + bytes(8)), load, emu.cell(), emu.cell())
        else: struct.pack_into('<fii', b, 0x38, load, emu.cell(), emu.cell())
        return b
    return chain(emu.rng.choice([1, 1, 2]), make, (0x4c, 0x4d, 0x4e, 0x4f) if named else (0x44, 0x45, 0x46))
def group(named, most):
    """the lists, a parent's linked at +0x18"""
    rng, link = emu.rng, 0
    for _ in range(rng.choice([1, 1, 2, 3])):
        n = rng.choice([0, 1, 3, most])
        g = emu.rnd(0x28); struct.pack_into('<IIQQ', g, 8, n, 0, emu.new(q(*[entry(named) for _ in range(n)])) if n else 0, link)
        link = emu.new(g)
    return bytes(emu.uc.mem_read(link, 0x28))
def config():
    b = emu.rnd(0x90)
    most = emu.rng.choice([5, 5, 16, 34])
    b[0x38:0x60] = group(True, emu.rng.choice([1, 2, most])); b[0x60:0x88] = group(False, most)
    return b
def stage():
    b = emu.rnd(0x3d8); rng = emu.rng
    half = emu.half
    lo, hi = ([-half] * 3, [half] * 3) if rng.random() < 0.6 else ([-half + rng.choice([129, 252]), -half - 60, -half + rng.choice([252, 129])], [half + 250, half + 40, half + 125])
    struct.pack_into('<6i', b, 0x70, *hi, *lo); b[0x350] = rng.choice([0, 1, 1, 2, 3])
    return b
def resource(obj, refs):
    rng, b = emu.rng, emu.rnd(0x180)
    name = b'Game/Name' + bytes(7); struct.pack_into('<Qi', b, 0x38, emu.new(name), len(name))
    struct.pack_into('<QQI', b, 0x150, obj, rng.choice([0, 0x10500000, 0x10500001]), 0)
    struct.pack_into('<I', b, 0x164, refs if obj else refs + 4); return emu.new(b)
def queue():
    rng, b = emu.rng, emu.rnd(0x80)
    struct.pack_into('<Q', b, 0x18, emu.new(q(emu.vtable(v20=S_FILTER))))
    struct.pack_into('<i', b, 0x60, 4); struct.pack_into('<Q', b, 0x68, emu.new(bytes(32)))
    struct.pack_into('<ii', b, 0x70, *rng.choice([(0, 0), (3, 1), (4, 0), (5, 1)])); return emu.new(b)
def string(b, o, text):
    """a FixedSafeString<256> at o of the object (its buffer made apart; what a buffer holds past the text is 0)"""
    struct.pack_into('<Qi', b, o, emu.new(text + bytes(256 - len(text))), 256)
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST, v60=S_SEED)
    emu.half = rng.choice([125, 500, 1000, 2000])
    mid = emu.half // 125
    emu.cell = lambda: rng.choice([mid, mid - 1, mid + 1, mid + rng.randrange(-4, 4), rng.randrange(-1, 2 * mid + 2)])
    spread = rng.choice([100, 300, emu.half])
    emu.position = [fb(rng.uniform(-spread, spread)) for _ in range(3)]
    # near a window's edge, the old windows next to the new ones
    near, shift = rng.random() < 0.6, rng.choice([(125, 1000), (188, 1500)])
    if near:
        for i in (0, 2): emu.position[i] = fb(-emu.half + rng.choice([125 * rng.randrange(2, 2 * mid + 1) + shift[0], 1000 * rng.randrange(0, 3) + shift[1]]) + rng.uniform(-14, 14))
    first = lambda i, size, off: int((bf(emu.position[i]) - off + emu.half) / size) + rng.choice([-1, 0, 1])
    windows = [first(0, 125, shift[0]), first(2, 125, shift[0]), first(0, 1000, shift[1]), first(2, 1000, shift[1])]
    if rng.random() < 0.05: emu.position[0] = 0x7fc00000
    stages = [chain(rng.choice([1, 2]), stage, (0x88, 0x89, 0x395)) for _ in range(2)]
    new = resource(rng.choice([stages[0]] * 20 + [0]), rng.choice([0, 1, 5]))
    old = rng.choice([new] * 12 + [0, resource(stages[1], rng.choice([1, 2])), resource(0, 1), resource(stages[0], 3)])
    owner = emu.rnd(0x40); struct.pack_into('<Q', owner, 0x38, rng.choice([new] * 20 + [0])); owner = emu.new(owner)
    make_config = lambda: resource(rng.choice([chain(rng.choice([1, 2]), config, (0x88, 0x89))] * 6 + [0]), rng.choice([1, 1, 2, 4]))
    loaded = rng.choice([0] + [make_config()] * 8)
    m = emu.rnd(0x400)
    string(m, 0x20, rng.choice([b'Bake/Scene/HF_%s_%u_%u.bkres'] * 12 + [b'']))
    string(m, 0x140, b''); string(m, 0x2d8, b'Bake/Scene/Extra.bkres')
    struct.pack_into('<QQ', m, 0x130, old, rng.choice([loaded, loaded, 0]))
    struct.pack_into('<iiQQQ', m, 0x250, rng.choice([0, 1, 1, 2]), 0, rng.choice([0, 0x10600000]), 0, rng.choice([0] + [make_config()] * 6))
    n = rng.choice([0, 1, 4, 16, 16, 16, 18])
    keys, slots = bytearray(), bytearray()
    for _ in range(max(n, 1)):
        keys += struct.pack('<iiIBBH', emu.cell(), emu.cell(), rng.choice([0, 0, 1]), rng.choice([0, 0, 0, 1, 2]), 0, 0)
        s = emu.rnd(0x158); s[0], s[1] = rng.choice([0, 1, 2, 2]), rng.choice([0, 1]); slots += s
    struct.pack_into('<iIQ', m, 0x270, n, 0, emu.new(bytes(rng.choice([0, 1, 1, 2]) for _ in range(max(n, 1)))))
    struct.pack_into('<iIQ', m, 0x280, rng.choice([n, n, n, max(n - 1, 0)]), 0, emu.new(keys))
    struct.pack_into('<iIQ', m, 0x290, rng.choice([n, n, n, max(n - 1, 0)]), 0, emu.new(slots))
    struct.pack_into('<5i', m, 0x2a0, rng.choice([2] * 14 + [1, 0, 3]), *windows)
    m[0x2b4], m[0x2b5], m[0x2b6] = rng.choice([0, 1, 1, 2]), rng.choice([0, 0, 1, 2]), rng.choice([0, 1, 1, 2, 3])
    emu.spare = emu.new(emu.rnd(0x40))
    state = emu.rnd(0x40); struct.pack_into('<Q', state, 0, emu.vtable(v10=S_UPDATE)); state = emu.new(state)
    struct.pack_into('<QQ', m, 0x3e8, emu.new(bytes(16)), rng.choice([0, state, state])); m[0x3f8] = rng.choice([0, 1])
    stream = emu.rnd(0xc0); levels = rng.choice([0, 1, 2, 4])
    struct.pack_into('<i', stream, 0x98, levels); struct.pack_into('<iIQ', stream, 0xa8, rng.choice([levels, 1]), 0, emu.new(emu.rnd(0x28 * 4)))
    scene = emu.rnd(0x170); struct.pack_into('<Q', scene, 0x18, emu.new(stream)); struct.pack_into('<i', scene, 0x168, rng.choice([2, 2, 1]))
    probes = emu.rnd(0xa8); struct.pack_into('<Q', probes, 0xa0, emu.new(scene))
    f = emu.new(q(emu.new(q(emu.vtable(v98=S_OBJECT, v30=S_FOCUS)))))
    g = (owner, queue(), f, emu.new(probes))
    for a, v in zip((G_STAGE, G_QUEUE, G_FOCUS, G_PROBES), g): emu.put(a, 'Q', v)
    emu.uc.mem_write(DATA + 8, q(*g, state, emu.spare))
    emu.run(out, 0, 0x8083fba0, [emu.new(m)])
main(case, emu.report, 3000)
