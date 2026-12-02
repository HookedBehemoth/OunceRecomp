# Runs the engine's fluid_update 0x8048b8a0 under unicorn, with the height map's functions, f_8113f450 and the $parent walks
# from the image. Stubbed: the main camera's lookup, the view's registration 0x834bf750, the mutex, the casts (the result is
# [object+8]), a flag object's ready count, an array's own GetItem / GetCount where the case takes a class of its own, the
# release filter, the name hash and its seed, the thread slots and the core's number (all logged); powf and sinf are
# computed here. The stack is filled with kUnset, so the words the engine leaves unset are known.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/fluid_update/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8048b8a0, 0x8048d2d8),),
          code=((0x8048d940, 0x8048d9a0), (0x8048e900, 0x8048f330), (0x8048f330, 0x8048f3e8), (0x8048f3f0, 0x8048f4d8),
                (0x80839480, 0x80839530), (0x80722c50, 0x80722d98), (0x811fc010, 0x811fc0f0), (0x82bf1860, 0x82bf1910),
                (0x831c8970, 0x831c8a70), (0x80839a90, 0x80839b40), (0x831db490, 0x831db540), (0x8113f450, 0x8113f540)))
UNSET = struct.pack('<I', 0xa5a5a5a5) * 0x400
T_ITEM, T_COUNT, T_FILTER, T_SEED, T_HASH = 1, 2, 3, 4, 5
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
S_READY = emu.stub(lambda: emu.u32(emu.x(0) + 0x38))
def item():
    r = emu.u64(emu.x(0) + 0x18) + 12 * (emu.x(1) & 1); emu.log(T_ITEM, emu.x(0), emu.x(1) & 0xffffffff, r); return r
S_ITEM = emu.stub(item)
def count():
    r = emu.u32(emu.x(0) + 0x24); emu.log(T_COUNT, emu.x(0), r); return r
S_COUNT = emu.stub(count)
def filt():
    r = emu.rng.choice([0, 1]); emu.log(T_FILTER, emu.x(0), emu.x(1), r); return r
S_FILTER = emu.stub(filt)
def seed():
    r = emu.rng.getrandbits(40); emu.log(T_SEED, emu.x(0), r); return r
S_SEED = emu.stub(seed)
def hsh():
    r = emu.rng.choice([0, emu.rng.getrandbits(64)]); emu.log(T_HASH, emu.x(0), emu.x(1), r); return r
emu.on(0x80689bf0, hsh)
for gd in (0x84df44c8, 0x84e5e1b8, 0x84e41660): emu.uc.mem_write(gd, b'\x01')
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84c9e840, 0x84ca2d70): emu.uc.mem_write(imgq(g), b'\x01')
G_FLAGS, G_878, G_STAGE, G_QUEUE = (imgq(a) for a in (0x84c9e180, 0x84c9e878, 0x84c9e8a0, 0x84ca0448))
PLAIN = {8: (0x834b03d0, 0x834b03c0), 12: (0x834afa30, 0x834afa20), 16: (0x834aff20, 0x834aff10)}

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]))
    struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def array(depth):
    rng = emu.rng
    b = emu.rnd(0x28)
    kind = rng.choice([8, 12, 12, 12, 16, 0])
    it, ct = PLAIN.get(kind, (S_ITEM, S_COUNT))
    if rng.random() < 0.1: ct = S_COUNT
    struct.pack_into('<Q', b, 0, emu.vtable(v78=it, v80=ct))
    struct.pack_into('<Q', b, 0x10, emu.new(array(depth - 1)) if depth and rng.random() < 0.5 else 0)
    n = rng.choice([0, 1, 2, 3])
    struct.pack_into('<Q', b, 0x18, emu.new(b''.join(struct.pack('<f', f32(rng.uniform(-100, 100))) for _ in range(24))))
    struct.pack_into('<i', b, 0x24, n)
    return b
def node(parents):
    rng = emu.rng
    b = emu.rnd(0x90)
    header(b, parents)
    struct.pack_into('<Q', b, 0x38, emu.new(rng.choice([b'\0', b'field\0', b'field\0', b'field\0'])))
    b[0x40:0x68] = array(2)
    struct.pack_into('<7f', b, 0x68, *(f32(rng.uniform(-500, 500)) for _ in range(7)))
    for o in range(0x84, 0x89): b[o] = rng.choice([0, 1, 1])
    return emu.new(b)
def table(objects):
    rng = emu.rng
    n = rng.choice([0, 1, 5, 8])
    slots = bytearray(8 * max(n, 1))
    for i in range(n): struct.pack_into('<II', slots, 8 * i, rng.choice([0, 0xaae0bd8b, 0xaae0bd8b, rng.getrandbits(32) | 1, rng.getrandbits(32) | 1]), rng.randrange(6))
    return (emu.new(slots) if rng.random() < 0.9 else 0), n
def flags():
    rng = emu.rng
    b = emu.rnd(0x100)
    s, n = table(False); struct.pack_into('<QII', b, 0x20, s, 0, n)
    struct.pack_into('<IIQ', b, 0x10, rng.choice([1, 4]), 0, emu.new(emu.rnd(0x18 * 6)))
    s, n = table(True); struct.pack_into('<QII', b, 0x80, s, 0, n)
    objs = bytearray()
    for _ in range(6):
        o = emu.rnd(0x40); struct.pack_into('<Q', o, 0, emu.vtable(v20=S_READY))
        struct.pack_into('<Q', o, 0x28, emu.new(struct.pack('<I', rng.choice([0, 1, 2, 3])))); struct.pack_into('<i', o, 0x38, rng.choice([0, 1, 2, -1])); objs += o
    struct.pack_into('<IIQ', b, 0x70, rng.choice([1, 4]), 0, emu.new(objs))
    return emu.new(b)
T_TLS, T_CORE = 6, 7
def tls():
    r = emu.tls.get(emu.x(0) & 0xffffffff, 0); emu.log(T_TLS, emu.x(0) & 0xffffffff, r); return r
emu.on(0x83c61cf0, tls)
def core():
    r = emu.rng.randrange(8); emu.log(T_CORE, r); return r
emu.on(0x83c61f60, core)
emu.on(0x83c61e50, lambda: None)
def waited(): raise RuntimeError('a wait')
emu.on(0x8012f790, waited)
G_PLAYER, G_GSYS, G_CAMERAS, G_TIMER, G_THREADS, G_REGISTRY, G_CORESLOT = (imgq(a) for a in (0x84c9e740, 0x84c9e870, 0x84c9e888, 0x84c9e890, 0x84c9dc40, 0x84cb4890, 0x84ca78d0))
G_EVENT, G_VIEWS, G_RANDOM = (imgq(a) for a in (0x84c9e090, 0x84ca2d60, 0x84c9df08))
for a, v in ((0x84eb4b20, G_TIMER), (0x84eb0d90, G_THREADS), (0x84e9f668, G_REGISTRY), (0x84e9f7ac, G_CORESLOT)): assert a == v
T_LOCK, T_UNLOCK, T_VIEW, T_CAM = 8, 9, 10, 11
def powf():
    try: v = f32(math.pow(bf(emu.s(0)), bf(emu.s(1))))
    except (ValueError, OverflowError): v = float('nan')
    emu.set_s(0, fb(v))
emu.on(0x83c61d10, powf); emu.on(0x83c61d50, lambda: emu.set_s(0, fb(f32(math.sin(bf(emu.s(0)))))))
emu.on(0x83c62460, lambda: emu.log(T_LOCK, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(T_UNLOCK, emu.x(0)))
def register():
    assert emu.x(4) == 0x83d07e0a
    i = emu.rng.getrandbits(31); d = emu.x(1)
    emu.log(T_VIEW, emu.x(0), emu.x(2), emu.x(3), emu.x(5) & 0xffffffff, emu.u64(d), emu.u32(d + 8), emu.u64(d + 0x10), emu.u64(d + 0x18), i); return i
emu.on(0x834bf750, register)
emu.on(0x80bec0b0, lambda: 0)
emu.on(0x8035a0f0, lambda: (emu.log(T_CAM, emu.x(0), emu.camera), emu.camera)[1])
STAGES = [b'HyruleField_Adult', b'HyruleField_Child', b'KakarikoVillage', b'Dungeon', b'', b'HyruleField', b'DungeonB', b'Kokiri']

def stage(params):
    rng = emu.rng
    made = []
    for _ in range(rng.choice([1, 2, 3])):
        b = emu.rnd(0x3d8); header(b, made)
        struct.pack_into('<Q', b, 0x100, emu.new(rng.choice(STAGES) + bytes(8)))
        struct.pack_into('<Q', b, 0x168, rng.choice(params))
        b[0x371] = rng.choice([0, 1, 1]); b[0x3c5] = rng.choice([0, 1, 1])
        made.append(emu.new(b))
    cast = made[-1] if rng.random() < 0.9 else 0
    emu.put(made[-1] + 8, 'Q', cast)   # (the cast's result; not 0 also says it has a parent)
    r = emu.rnd(0x168)
    struct.pack_into('<Qi', r, 0x38, emu.new(b'stage/name\0\0\0\0\0\0'), 12)
    struct.pack_into('<Q', r, 0x150, made[-1] if rng.random() < 0.9 else 0)
    struct.pack_into('<I', r, 0x164, rng.choice([0, 1, 5]))
    o = emu.rnd(0x40); struct.pack_into('<Q', o, 0x38, emu.new(r) if rng.random() < 0.9 else 0)
    return emu.new(o)
def queue():
    rng = emu.rng
    b = emu.rnd(0x80)
    f = emu.new(q(emu.vtable(v20=S_FILTER)))
    struct.pack_into('<Q', b, 0x18, f)
    struct.pack_into('<i', b, 0x60, 4); struct.pack_into('<Q', b, 0x68, emu.new(bytes(32)))
    struct.pack_into('<ii', b, 0x70, *rng.choice([(0, 0), (3, 1), (4, 0), (5, 1)]))
    return emu.new(b)

def floats(n, r): return struct.pack('<%df' % n, *(f32(emu.rng.uniform(-r, r)) for _ in range(n)))
def timer():
    rng, b = emu.rng, emu.rnd(0x1c8)
    for o in (0, 8, *range(0x20, 0x140, 0x30), *range(0x28, 0x140, 0x30)): struct.pack_into('<f', b, o, rng.choice([0.5, 1.0, 2.0, 0.0167]))
    struct.pack_into('<I', b, 0x1c4, rng.choice([0, 1, 1, 1]))
    jobs = emu.rnd(0x70); ids = [0x100 + i for i in range(6)]
    struct.pack_into('<6I', jobs, 0x20, *ids); struct.pack_into('<I', jobs, 0x68, 0x200)
    system = emu.rnd(0x458); struct.pack_into('<Q', system, 0x80, emu.new(jobs) if rng.random() < 0.9 else 0); struct.pack_into('<I', system, 0x450, 0x300)
    registry = emu.rnd(0x50); struct.pack_into('<I', registry, 0x48, 11)
    thread = emu.rnd(0xd8)
    struct.pack_into('<I', thread, 0xa8, rng.choice([*ids, 0x200, 0x300, 0x300, 0x400])); struct.pack_into('<I', thread, 0xd0, rng.choice([0x10] * 8 + [0x11, 0]))
    emu.tls = {11: emu.new(thread) if rng.random() < 0.9 else 0, 12: rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8])}
    return [emu.new(b), emu.new(system), emu.new(registry)], rng.choice([12, 12, 13])

def event():
    rng = emu.rng
    if rng.random() < 0.3: return 0
    names = emu.rnd(0xf20); items = []
    for _ in range(3):
        name = rng.choice([b'HidingHole_Entry_01', b'HidingHole_Entry_01', b'HidingHole_Entry_0', b'', b'Other'])
        item = emu.rnd(0x18); struct.pack_into('<Qi', item, 8, emu.new(name + bytes(1 + 8)), len(name) + rng.choice([1, 1, 1, 4])); items.append(emu.new(item) if rng.random() < 0.95 else 0)
    struct.pack_into('<i', names, 0xeb0, rng.choice([3, 3, 3, 1, 0, -1])); struct.pack_into('<Q', names, 0xeb8, emu.new(q(*items)) if rng.random() < 0.95 else 0)
    struct.pack_into('<i', names, 0xf18, rng.choice([0, 1, 2]))
    e = emu.rnd(0x70); struct.pack_into('<Q', e, 0x68, emu.new(names) if rng.random() < 0.9 else 0)
    return emu.new(e)
def area():
    rng, b = emu.rng, emu.rnd(0x220)
    b[0:0x74] = floats(29, 3)
    struct.pack_into('<f', b, 0x28, rng.choice([0.2, 0.25, 2.0]))
    for i in range(6):
        o = 0x78 + 0x40 * i
        b[o + 0xc:o + 0x28] = floats(7, 2)
        struct.pack_into('<5f', b, o + 0x28, rng.choice([1.0, 10.0, 25.0, 0.5]), 0.25, rng.random(), rng.random(), rng.random())
    struct.pack_into('<i', b, 0x1f8, rng.choice([0, 0, 1, 2, 3, 5, -1, -7]))
    for o in (*range(0x1fc, 0x204), 0x210, 0x218): b[o] = rng.choice([0, 1, 1, 2])
    b[0x204:0x20c] = floats(2, 2); b[0x214:0x218] = floats(1, 3)
    return bytes(b)
def views():
    """the texture view manager"""
    rng = emu.rng
    base, cnt = rng.choice([0, 3, 100]), rng.choice([0, 1, 4, 8])
    m = emu.new(emu.rnd(0xa70)); slots = emu.new(emu.rnd(0x28 * 8)); items = emu.alloc(0x80)
    for k in range(8): emu.put(slots + 0x28 * k, 'i', rng.choice([0, 1, 1, 2, 5, -1]))
    emu.put(m + 0x9f0, 'IIQ', cnt, 0, slots)
    for k in range(2):
        c = rng.choice([0, 1, 3, 7]); emu.put(m + 0xa00 + 16 * k, 'iiQ', c, rng.choice([0, c, c + 1, 8]), items + 0x40 * k)
    emu.put(m + 0xa60, 'BBH', rng.choice([0, 1, 2, 255]), 0, base)
    vid = lambda: rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 9, rng.getrandbits(31)]) & 0xffffffff
    return m, vid
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST, v60=S_SEED)
    emu.uc.mem_write(STK + 0x80000 - 0x1000, UNSET)
    made = []
    for _ in range(rng.choice([1, 2, 3])): made.append(node(made))
    g = [flags(), emu.new(emu.rnd(0x128)), stage(made), queue()]
    emu.put(g[1] + 0x120, 'I', rng.choice([0, 0, 0x200, 0x100]))
    for a, v in zip((G_FLAGS, G_878, G_STAGE, G_QUEUE), g): emu.put(a, 'Q', v)
    frame, slot = timer()
    for a, v in zip((G_TIMER, G_THREADS, G_REGISTRY), frame): emu.put(a, 'Q', v)
    emu.put(G_CORESLOT, 'I', slot)
    vfx = emu.rnd(0x500)
    struct.pack_into('<I', vfx, 0x2fc, rng.choice([0, 0, 0x200, 0xfffffdff, 0xffffffff]))
    vfx[0x3a8:0x3b4] = floats(3, 60); vfx[0x450:0x45c] = floats(3, 60); vfx[0x46c:0x470] = floats(1, 3); vfx[0x478:0x484] = floats(3, 2)
    if rng.random() < 0.5: struct.pack_into('<I', vfx, 0x450, 0x7fc00000)
    vfx = emu.new(vfx)
    cameras, ev = emu.new(emu.rnd(0x20)), event()
    look = emu.rnd(0x60); eye = [rng.uniform(-60, 60) for _ in range(3)]; s = rng.choice([5.0, 5.0, 5.0, 1e-15, 3e19])
    struct.pack_into('<6f', look, 0x38, *(([0.0] * 3 if s != 5.0 else eye) + [rng.uniform(-s, s) + (0 if s != 5.0 else e) for e in eye]))
    cam = emu.rnd(0x10); struct.pack_into('<Q', cam, 8, emu.new(look)); emu.camera = emu.new(cam) if rng.random() < 0.95 else 0
    light = emu.rnd(0x1b0); light[0x128:0x138] = floats(4, 2); light[0x178:0x17c] = floats(1, 4); light[0x198:0x1a4] = floats(3, 1)
    fog = emu.rnd(0x20); fog[0x18] = rng.choice([0, 1, 2, 3])
    scene = emu.rnd(0xc58); struct.pack_into('<Q', scene, 0x9a8, emu.new(light)); struct.pack_into('<Q', scene, 0xc50, rng.choice([0, emu.new(fog), emu.new(fog)]))
    player = emu.rnd(0x1f0); struct.pack_into('<Q', player, 0x1e8, emu.new(scene)); player = emu.new(player)
    manager, vid = views()
    random_ = emu.new(emu.rnd(16))
    for a, v in zip((G_PLAYER, G_GSYS, G_CAMERAS, G_EVENT, G_VIEWS, G_RANDOM), (player, vfx, cameras, ev, manager, random_)): emu.put(a, 'Q', v)
    emu.uc.mem_write(DATA + 8, q(*g, *frame, slot, vfx, cameras, ev, player, manager, random_))
    emu.uc.mem_write(DATA + 0x80, q(*(made + [0] * (3 - len(made)))))
    # the fluid
    count = rng.choice([0, 1, 2])
    records = []
    for _ in range(2):
        r = emu.rnd(0x1600)
        for o in (0x8, 0xc8, 0x530, 0x5f0, 0xc68, 0xd28): struct.pack_into('<I', r, o + 0x68, vid())
        for o in (0xe70, 0x1060, 0x1158, 0x1250): struct.pack_into('<I', r, o + 0x68, vid()); struct.pack_into('<I', r, o + 0xec, rng.choice([0, 1, 2]))
        for o in (0x208, 0x730, 0xe68): struct.pack_into('<i', r, o, rng.choice([0, 1]))
        r[0x1538:0x15c0] = emu.block(0x2c0)
        struct.pack_into('<3i', r, 0x15c8, *(rng.randrange(-90, 90) for _ in range(3)))
        near = rng.choice([0.1, 0.3, 1, 20])
        struct.pack_into('<3f', r, 0x15d4, *(e + rng.uniform(-near, near) for e in eye))
        struct.pack_into('<2i2f3i', r, 0x15e0, rng.randrange(-90, 90), rng.randrange(-90, 90), rng.choice([0.0, rng.uniform(0, 60)]), rng.uniform(0, 9), 1, 2, 3)
        records.append(bytes(r))
    f = emu.rnd(0x28a8)
    fl = rng.choice([0, 0, 1, 1 << 20, 1 << 22, 1 << 25]) | rng.choice([0, 0, 1 << 23]) | rng.choice([0, 0, 0, 1 << 18]) | rng.choice([0, 2, 8, 1 << 14, 1 << 15, 1 << 9, 1 << 10, 1 << 26, 1 << 27])
    struct.pack_into('<I', f, 8, fl); f[0x30] = rng.choice([1] * 20 + [0, 2])
    f[0x4c:0x78] = floats(11, 2); struct.pack_into('<2f', f, 0x50, rng.uniform(0.5, 1), rng.uniform(0.5, 1))
    struct.pack_into('<IIQ', f, 0x78, count, 0, emu.new(b''.join(records)))
    struct.pack_into('<3i', f, 0x88, 1, rng.choice([0, 1, 3, 9]), rng.choice([0, -1]))
    for i in range(4): f[0xa0 + 0x220 * i:0xa0 + 0x220 * (i + 1)] = area()
    f[0x2860:0x2880] = floats(8, 3)
    struct.pack_into('<i', f, 0x2890, rng.choice([-1, 0, 1, 2]))
    f[0x2894:0x2898] = bytes((rng.choice([0, 0, 1, 2, 3]), rng.choice([0, 1, 2, 3]), rng.choice([0, 0, 1, 2]), 0))
    struct.pack_into('<iBBBB', f, 0x2898, rng.choice([0, 1, 2, 3, 4, -1]), rng.choice([0, 0, 1, 2]), 0, 0, 0)
    struct.pack_into('<2f', f, 0x28a0, rng.choice([0.0, 3.0, 80.5, 81.0, 90.0]), 1.0)
    camera = emu.rnd(0x480); camera[0x108:0x138] = floats(12, 5); camera[0x1a8:0x1e8] = floats(16, 3)
    view = emu.rnd(0x20); view[8] = rng.choice([0, 1, 2, 5]); struct.pack_into('<Q', view, 0x18, emu.new(camera))
    model = emu.rnd(0x1b38); struct.pack_into('<f', model, 0x1b30, rng.choice([0.0, 0.00005, 1.0, 1.0, 1.0, -1.0]))
    emu.run(out, 0, 0x8048b8a0, [emu.new(f), emu.new(model), emu.new(view)])
main(case, emu.report, 2000)
